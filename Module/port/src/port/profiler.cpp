

#include "core/diagnostics/log.hpp"
#include "port/rva_slot.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <dlfcn.h>
#include <map>
#include <string>
#include <sys/syscall.h>
#include <thread>
#include <ucontext.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace
{
constexpr int kSlots = 4;
const char* const kSlotNames[kSlots] = {"boundary guard (__index/__newindex/__namecall)", "stepHook", "slot2", "slot3"};
std::atomic<uint64_t> g_calls[kSlots];
std::atomic<uint64_t> g_ns[kSlots];

constexpr uint32_t kRing = 16384;
std::atomic<uint32_t> g_head{0};
uintptr_t g_ring[kRing];
std::atomic<bool> g_started{false};

void OnSample(int, siginfo_t*, void* uc)
{
    const uint32_t i = g_head.fetch_add(1, std::memory_order_relaxed) % kRing;
    g_ring[i] = static_cast<uintptr_t>(static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_RIP]);
}

struct ThreadCpu
{
    uint64_t ticks = 0;
    std::string comm;
};

std::unordered_map<int, ThreadCpu> ReadThreads()
{
    std::unordered_map<int, ThreadCpu> out;
    DIR* d = opendir("/proc/self/task");
    if (!d)
        return out;
    while (dirent* e = readdir(d))
    {
        const int tid = std::atoi(e->d_name);
        if (tid <= 0)
            continue;
        char path[64];
        std::snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
        FILE* f = std::fopen(path, "r");
        if (!f)
            continue;
        char buf[1024];
        const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
        std::fclose(f);
        buf[n] = 0;
        const char* open = std::strchr(buf, '(');
        const char* close = std::strrchr(buf, ')');
        if (!open || !close)
            continue;
        ThreadCpu t;
        t.comm.assign(open + 1, close);
        
        unsigned long long utime = 0, stime = 0;
        const char* p = close + 2;
        int field = 3;
        while (*p && field < 14)
        {
            if (*p == ' ')
                ++field;
            ++p;
        }
        if (std::sscanf(p, "%llu %llu", &utime, &stime) == 2)
            t.ticks = utime + stime;
        out[tid] = std::move(t);
    }
    closedir(d);
    return out;
}

std::string Bucket(uintptr_t a)
{
    const auto image = ::sober::port::roblox_image();
    char b[200];
    if (image.contains(a))
    {
        std::snprintf(b, sizeof(b), "roblox+0x%llx", static_cast<unsigned long long>((a - image.base) & ~uintptr_t(0xff)));
        return b;
    }
    Dl_info di{};
    if (dladdr(reinterpret_cast<void*>(a), &di) && di.dli_fname)
    {
        const char* slash = std::strrchr(di.dli_fname, '/');
        const char* lib = slash ? slash + 1 : di.dli_fname;
        if (di.dli_sname)
            std::snprintf(b, sizeof(b), "%s:%s", lib, di.dli_sname);
        else
            std::snprintf(b, sizeof(b), "%s+0x%llx", lib,
                          static_cast<unsigned long long>((a - reinterpret_cast<uintptr_t>(di.dli_fbase)) & ~uintptr_t(0xff)));
        return b;
    }
    FILE* f = std::fopen("/proc/self/maps", "r");
    std::string name = "?";
    if (f)
    {
        char line[512];
        while (std::fgets(line, sizeof(line), f))
        {
            unsigned long lo = 0, hi = 0;
            if (std::sscanf(line, "%lx-%lx", &lo, &hi) == 2 && a >= lo && a < hi)
            {
                char* nl = std::strchr(line, '\n');
                if (nl)
                    *nl = 0;
                const char* sp = std::strrchr(line, ' ');
                std::snprintf(b, sizeof(b), "[%s]+0x%llx", sp && sp[1] ? sp + 1 : "anon",
                              static_cast<unsigned long long>((a - lo) & ~uintptr_t(0xff)));
                name = b;
                break;
            }
        }
        std::fclose(f);
    }
    return name;
}

void Run()
{
    const int sig = SIGRTMIN + 7;
    struct sigaction sa
    {
    };
    sa.sa_sigaction = OnSample;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);

    const long hz = sysconf(_SC_CLK_TCK);
    const pid_t pid = getpid();
    const pid_t self = static_cast<pid_t>(syscall(SYS_gettid));
    auto prev = ReadThreads();
    std::vector<int> hot;
    uint64_t prevCalls[kSlots]{}, prevNs[kSlots]{};
    std::unordered_map<int, uint64_t> windowTicks;
    std::unordered_map<int, std::string> names;
    int tick = 0;
    uint32_t ringRead = 0;

    for (;;)
    {
        for (int i = 0; i < 100; ++i) 
        {
            for (int tid : hot)
                syscall(SYS_tgkill, pid, tid, sig);
            timespec ts{0, 10 * 1000 * 1000};
            nanosleep(&ts, nullptr);
        }

        auto now = ReadThreads();
        std::vector<std::pair<uint64_t, int>> deltas;
        for (auto& [tid, t] : now)
        {
            auto it = prev.find(tid);
            const uint64_t d = it != prev.end() && t.ticks >= it->second.ticks ? t.ticks - it->second.ticks : 0;
            windowTicks[tid] += d;
            names[tid] = t.comm;
            if (tid != self)
                deltas.emplace_back(d, tid);
        }
        prev = std::move(now);
        std::sort(deltas.rbegin(), deltas.rend());
        hot.clear();
        for (size_t i = 0; i < deltas.size() && i < 3; ++i)
            if (deltas[i].first > 0)
                hot.push_back(deltas[i].second);

        if (++tick % 5 != 0)
            continue;

        
        std::vector<std::pair<uint64_t, int>> top;
        for (auto& [tid, t] : windowTicks)
            top.emplace_back(t, tid);
        std::sort(top.rbegin(), top.rend());
        std::string line = "threads (CPU% over 5 s):";
        for (size_t i = 0; i < top.size() && i < 8; ++i)
        {
            char b[96];
            std::snprintf(b, sizeof(b), " %d:%s=%.0f%%", top[i].second, names[top[i].second].c_str(),
                          100.0 * static_cast<double>(top[i].first) / static_cast<double>(hz * 5));
            line += b;
        }
        LOGF("Prof", "%s", line.c_str());
        windowTicks.clear();

        for (int s = 0; s < 2; ++s)
        {
            const uint64_t c = g_calls[s].load(), ns = g_ns[s].load();
            const uint64_t dc = c - prevCalls[s], dn = ns - prevNs[s];
            prevCalls[s] = c;
            prevNs[s] = ns;
            LOGF("Prof", "%s: %.0f calls/s, %.2f ms/s total, %.2f us avg", kSlotNames[s], dc / 5.0, dn / 5.0 / 1e6,
                 dc ? static_cast<double>(dn) / dc / 1e3 : 0.0);
        }

        const uint32_t head = g_head.load();
        const uint32_t count = std::min<uint32_t>(head - ringRead, kRing);
        std::map<std::string, int> hist;
        for (uint32_t i = head - count; i != head; ++i)
            hist[Bucket(g_ring[i % kRing])]++;
        ringRead = head;
        std::vector<std::pair<int, std::string>> sorted;
        for (auto& [k, v] : hist)
            sorted.emplace_back(v, k);
        std::sort(sorted.rbegin(), sorted.rend());
        std::string h = "hot pcs (" + std::to_string(count) + " samples):";
        for (size_t i = 0; i < sorted.size() && i < 14; ++i)
            h += " " + sorted[i].second + "=" + std::to_string(sorted[i].first);
        LOGF("Prof", "%s", h.c_str());
    }
}
} 

extern "C" void orion_prof_add(int slot, uint64_t ns)
{
    if (slot < 0 || slot >= kSlots)
        return;
    g_calls[slot].fetch_add(1, std::memory_order_relaxed);
    g_ns[slot].fetch_add(ns, std::memory_order_relaxed);
}

extern "C" bool orion_prof_enabled()
{
    static const bool on = [] {
        const char* v = std::getenv("ORION_PROF");
        return v && v[0] == '1';
    }();
    return on;
}

extern "C" void orion_prof_start()
{
    if (!orion_prof_enabled() || g_started.exchange(true))
        return;
    std::thread(Run).detach();
    LOGF("Prof", "sampling profiler started");
}
