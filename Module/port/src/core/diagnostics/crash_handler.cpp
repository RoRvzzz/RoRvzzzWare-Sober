

#include "core/diagnostics/crash_handler.hpp"

#include "port/paths.hpp"

#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <string>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

namespace CrashHandler
{
namespace
{
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
constexpr size_t kSignalCount = sizeof(kSignals) / sizeof(kSignals[0]);

struct sigaction g_prev[kSignalCount];
std::atomic<bool> g_installed{false};
std::atomic<int> g_handling{0};
std::atomic<int> g_reports{0};

char g_crashPath[512];
char g_notePath[512];
char g_mapsBuf[256 * 1024]; 

alignas(16) unsigned char g_altStack[64 * 1024];

struct Out
{
    int fd;
    char buf[1024];
    size_t len;

    void flush()
    {
        size_t off = 0;
        while (off < len)
        {
            const ssize_t w = ::write(fd, buf + off, len - off);
            if (w <= 0)
                break;
            off += static_cast<size_t>(w);
        }
        len = 0;
    }
    void put(char c)
    {
        if (len == sizeof(buf))
            flush();
        buf[len++] = c;
    }
    void str(const char* s)
    {
        while (s && *s)
            put(*s++);
    }
    void strn(const char* s, size_t n)
    {
        for (size_t i = 0; i < n; ++i)
            put(s[i]);
    }
    void hex(uint64_t v, int width = 16)
    {
        char tmp[16];
        for (int i = 15; i >= 0; --i)
        {
            tmp[i] = "0123456789ABCDEF"[v & 0xF];
            v >>= 4;
        }
        strn(tmp + (16 - width), static_cast<size_t>(width));
    }
    void hexmin(uint64_t v)
    {
        str("0x");
        int w = 1;
        for (uint64_t t = v >> 4; t; t >>= 4)
            ++w;
        hex(v, w);
    }
    void dec(int64_t v)
    {
        char tmp[24];
        int n = 0;
        uint64_t u = v < 0 ? static_cast<uint64_t>(-v) : static_cast<uint64_t>(v);
        do
        {
            tmp[n++] = static_cast<char>('0' + u % 10);
            u /= 10;
        } while (u && n < 23);
        if (v < 0)
            put('-');
        while (n)
            put(tmp[--n]);
    }
};

bool SafeRead(uintptr_t address, uintptr_t& result)
{
    result = 0;
    iovec local{&result, sizeof(result)};
    iovec remote{reinterpret_cast<void*>(address), sizeof(result)};
    return ::syscall(SYS_process_vm_readv, ::getpid(), &local, 1UL, &remote, 1UL, 0UL) ==
           static_cast<long>(sizeof(result));
}

size_t g_mapsLen = 0;

void LoadMaps()
{
    g_mapsLen = 0;
    const int fd = ::open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    while (g_mapsLen < sizeof(g_mapsBuf) - 1)
    {
        const ssize_t r = ::read(fd, g_mapsBuf + g_mapsLen, sizeof(g_mapsBuf) - 1 - g_mapsLen);
        if (r <= 0)
            break;
        g_mapsLen += static_cast<size_t>(r);
    }
    ::close(fd);
    g_mapsBuf[g_mapsLen] = '\0';
}

uint64_t ParseHex(const char*& p)
{
    uint64_t v = 0;
    for (;; ++p)
    {
        const char c = *p;
        if (c >= '0' && c <= '9')
            v = (v << 4) | static_cast<uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f')
            v = (v << 4) | static_cast<uint64_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            v = (v << 4) | static_cast<uint64_t>(c - 'A' + 10);
        else
            return v;
    }
}

void WriteSymbol(Out& o, uintptr_t address)
{
    const char* p = g_mapsBuf;
    const char* end = g_mapsBuf + g_mapsLen;
    while (p < end)
    {
        const char* line = p;
        const char* eol = line;
        while (eol < end && *eol != '\n')
            ++eol;
        p = eol + 1;

        const char* q = line;
        const uint64_t lo = ParseHex(q);
        if (*q != '-')
            continue;
        ++q;
        const uint64_t hi = ParseHex(q);
        if (address < lo || address >= hi)
            continue;
        
        while (q < eol && *q == ' ')
            ++q;
        while (q < eol && *q != ' ')
            ++q;
        while (q < eol && *q == ' ')
            ++q;
        const uint64_t fileOff = ParseHex(q);
        
        for (int field = 0; field < 2; ++field)
        {
            while (q < eol && *q == ' ')
                ++q;
            while (q < eol && *q != ' ')
                ++q;
        }
        while (q < eol && *q == ' ')
            ++q;
        const char* name = q;
        for (const char* s = q; s < eol; ++s)
            if (*s == '/')
                name = s + 1;
        if (name < eol)
        {
            o.strn(name, static_cast<size_t>(eol - name));
            o.str("+");
            o.hexmin(address - lo + fileOff);
        }
        else
        {
            o.str("[anon ");
            o.hexmin(lo);
            o.str("]+");
            o.hexmin(address - lo);
        }
        return;
    }
    o.hexmin(address);
}

const char* SignalName(int sig)
{
    switch (sig)
    {
    case SIGSEGV:
        return "SIGSEGV";
    case SIGBUS:
        return "SIGBUS";
    case SIGFPE:
        return "SIGFPE";
    case SIGILL:
        return "SIGILL";
    case SIGABRT:
        return "SIGABRT";
    default:
        return "signal";
    }
}

void WriteReport(int fd, int sig, siginfo_t* info, void* uctx)
{
    Out o{fd, {}, 0};
    o.str("========================================\nRoRvzzz-Ware Crash Log (Linux)\n========================================\n\n");
    o.str("pid:    ");
    o.dec(::getpid());
    o.str("\ntid:    ");
    o.dec(::syscall(SYS_gettid));
    o.str("\nsignal: ");
    o.str(SignalName(sig));
    o.str(" (");
    o.dec(sig);
    o.str(") code=");
    o.dec(info ? info->si_code : 0);
    if (info && (sig == SIGSEGV || sig == SIGBUS))
    {
        o.str("\nfault address: ");
        o.hexmin(reinterpret_cast<uintptr_t>(info->si_addr));
    }

#if defined(__x86_64__)
    if (uctx)
    {
        const auto* uc = static_cast<const ucontext_t*>(uctx);
        const greg_t* g = uc->uc_mcontext.gregs;
        o.str("\npc:     ");
        WriteSymbol(o, static_cast<uintptr_t>(g[REG_RIP]));

        static const struct
        {
            const char* name;
            int idx;
        } regs[] = {{"RAX", REG_RAX}, {"RBX", REG_RBX}, {"RCX", REG_RCX}, {"RDX", REG_RDX}, {"RSI", REG_RSI},
                    {"RDI", REG_RDI}, {"RBP", REG_RBP}, {"RSP", REG_RSP}, {"RIP", REG_RIP}, {"R8 ", REG_R8},
                    {"R9 ", REG_R9},  {"R10", REG_R10}, {"R11", REG_R11}, {"R12", REG_R12}, {"R13", REG_R13},
                    {"R14", REG_R14}, {"R15", REG_R15}, {"EFL", REG_EFL}};
        o.str("\n\nregisters:\n");
        for (const auto& r : regs)
        {
            o.str(r.name);
            o.str(" = ");
            o.hex(static_cast<uint64_t>(g[r.idx]));
            o.put('\n');
        }

        o.str("\nstack:\n");
        const uintptr_t rsp = static_cast<uintptr_t>(g[REG_RSP]);
        for (int i = 0; i < 64; ++i)
        {
            uintptr_t value = 0;
            if (!SafeRead(rsp + static_cast<uintptr_t>(i) * sizeof(uintptr_t), value))
                break;
            if (!value)
                continue;
            o.str("  [");
            o.dec(i);
            o.str("] ");
            o.hex(value);
            o.str("  ");
            WriteSymbol(o, value);
            o.put('\n');
        }
    }
#endif
    o.str("\n========================================\n");
    o.flush();
}

void Forward(int sig, siginfo_t* info, void* uctx)
{
    for (size_t i = 0; i < kSignalCount; ++i)
    {
        if (kSignals[i] != sig)
            continue;
        const struct sigaction& p = g_prev[i];
        if (p.sa_flags & SA_SIGINFO)
        {
            if (p.sa_sigaction)
            {
                p.sa_sigaction(sig, info, uctx);
                return;
            }
        }
        else if (p.sa_handler == SIG_IGN)
        {
            return;
        }
        else if (p.sa_handler != SIG_DFL && p.sa_handler != nullptr)
        {
            p.sa_handler(sig);
            return;
        }
        
        
        struct sigaction d;
        std::memset(&d, 0, sizeof(d));
        d.sa_handler = SIG_DFL;
        ::sigaction(sig, &d, nullptr);
        if (sig == SIGABRT)
            ::raise(SIGABRT);
        return;
    }
}

void OnSignal(int sig, siginfo_t* info, void* uctx)
{
    const int savedErrno = errno;
    int expected = 0;
    
    if (g_handling.compare_exchange_strong(expected, 1) && g_reports.fetch_add(1) < 4 && g_crashPath[0])
    {
        LoadMaps();
        const int fd = ::open(g_crashPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (fd >= 0)
        {
            WriteReport(fd, sig, info, uctx);
            ::close(fd);
        }
        static const char kMsg[] = "[RoRvzzz-Ware] crash report written to Crashlogs/ under the RoRvzzzWare data dir\n";
        if (::write(STDERR_FILENO, kMsg, sizeof(kMsg) - 1) < 0)
        {
        }
        g_handling.store(0);
    }
    errno = savedErrno;
    Forward(sig, info, uctx);
}

void WriteCrashNote(const char* reason)
{
    if (!g_notePath[0])
        return;
    const int fd = ::open(g_notePath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0)
        return;
    Out o{fd, {}, 0};
    o.str("\n==== ");
    o.str(reason ? reason : "abort/terminate");
    o.str(" tid=");
    o.dec(::syscall(SYS_gettid));
    o.str(" ====\n");
    o.flush();
    ::close(fd);
}

void TerminateHandler()
{
    WriteCrashNote("std::terminate");
    std::abort();
}
} 

void Initialize()
{
    bool expected = false;
    if (!g_installed.compare_exchange_strong(expected, true))
        return;

    const std::string dir = sober::port::data_path("Crashlogs");
    sober::port::make_dirs(dir);
    const long pid = static_cast<long>(::getpid());
    std::snprintf(g_crashPath, sizeof(g_crashPath), "%s/Crashlog_%ld.txt", dir.c_str(), pid);
    std::snprintf(g_notePath, sizeof(g_notePath), "%s/Notes_%ld.log", dir.c_str(), pid);

    
    
    stack_t ss{};
    ss.ss_sp = g_altStack;
    ss.ss_size = sizeof(g_altStack);
    ss.ss_flags = 0;
    stack_t old{};
    if (::sigaltstack(nullptr, &old) == 0 && (old.ss_flags & SS_DISABLE))
        ::sigaltstack(&ss, nullptr);

    std::set_terminate(TerminateHandler);

    for (size_t i = 0; i < kSignalCount; ++i)
    {
        struct sigaction sa;
        std::memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = OnSignal;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        ::sigaction(kSignals[i], &sa, &g_prev[i]);
    }
}
} 
