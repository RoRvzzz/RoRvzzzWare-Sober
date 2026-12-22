

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <atomic>
#include <dlfcn.h>
#include <execinfo.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{
void Describe(uintptr_t addr, char* out, size_t cap)
{
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(addr), &info) && info.dli_fname)
    {
        std::snprintf(out, cap, "%s+0x%lx (%s)", info.dli_fname,
                      static_cast<unsigned long>(addr - reinterpret_cast<uintptr_t>(info.dli_fbase)),
                      info.dli_sname ? info.dli_sname : "?");
        return;
    }
    
    std::snprintf(out, cap, "0x%lx", static_cast<unsigned long>(addr));
    FILE* f = std::fopen("/proc/self/maps", "re");
    if (!f)
        return;
    char line[512];
    while (std::fgets(line, sizeof(line), f))
    {
        unsigned long lo = 0, hi = 0, off = 0;
        char path[256] = {};
        if (std::sscanf(line, "%lx-%lx %*s %lx %*s %*s %255[^\n]", &lo, &hi, &off, path) >= 3 && addr >= lo && addr < hi)
        {
            std::snprintf(out, cap, "0x%lx = map+0x%lx (off 0x%lx) %s", static_cast<unsigned long>(addr),
                          static_cast<unsigned long>(addr - lo), off, path);
            break;
        }
    }
    std::fclose(f);
}
} 

extern "C" __attribute__((visibility("default"))) int shutdown(int fd, int how)
{
    const int saved = errno;
    char who[400] = {};
    Describe(reinterpret_cast<uintptr_t>(__builtin_return_address(0)), who, sizeof(who));
    sockaddr_storage peer{};
    socklen_t len = sizeof(peer);
    const int family = ::getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &len) == 0 ? peer.ss_family : -1;
    char comm[32] = {};
    if (FILE* c = std::fopen("/proc/self/comm", "re"))
    {
        if (std::fgets(comm, sizeof(comm), c))
            comm[strcspn(comm, "\n")] = 0;
        std::fclose(c);
    }
    char buf[640];
    const int n = std::snprintf(buf, sizeof(buf), "[Sober][shutdown] pid=%d tid=%ld comm=%s fd=%d how=%d family=%d caller=%s\n",
                                ::getpid(), static_cast<long>(::syscall(SYS_gettid)), comm, fd, how, family, who);
    if (n > 0)
        (void)!::write(2, buf, static_cast<size_t>(n) < sizeof(buf) ? static_cast<size_t>(n) : sizeof(buf) - 1);
    
    
    static std::atomic<int> traced{0};
    if (traced.fetch_add(1) < 2)
    {
        void* frames[48];
        const int depth = ::backtrace(frames, 48);
        for (int i = 0; i < depth; ++i)
        {
            char where[400] = {};
            Describe(reinterpret_cast<uintptr_t>(frames[i]), where, sizeof(where));
            const int m = std::snprintf(buf, sizeof(buf), "[Sober][shutdown]   #%d %s\n", i, where);
            if (m > 0)
                (void)!::write(2, buf, static_cast<size_t>(m) < sizeof(buf) ? static_cast<size_t>(m) : sizeof(buf) - 1);
        }
        
        uintptr_t* fp = static_cast<uintptr_t*>(__builtin_frame_address(0));
        for (int i = 0; i < 40 && fp && (reinterpret_cast<uintptr_t>(fp) & 7) == 0; ++i)
        {
            const uintptr_t ret = fp[1];
            if (!ret)
                break;
            char where[400] = {};
            Describe(ret, where, sizeof(where));
            const int m = std::snprintf(buf, sizeof(buf), "[Sober][shutdown]   fp#%d %s\n", i, where);
            if (m > 0)
                (void)!::write(2, buf, static_cast<size_t>(m) < sizeof(buf) ? static_cast<size_t>(m) : sizeof(buf) - 1);
            uintptr_t* next = reinterpret_cast<uintptr_t*>(fp[0]);
            if (next <= fp || reinterpret_cast<uintptr_t>(next) - reinterpret_cast<uintptr_t>(fp) > (1u << 20))
                break;
            fp = next;
        }
    }
    
    
    static std::atomic<int> scanned{0};
    if (scanned.fetch_add(1) == 0)
    {
        unsigned long lo = 0, hi = 0, off = 0, slo = 0, shi = 0;
        uintptr_t base = 0;
        if (FILE* f = std::fopen("/proc/self/maps", "re"))
        {
            char line[512];
            const uintptr_t sp = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
            while (std::fgets(line, sizeof(line), f))
            {
                char perm[8] = {}, path[256] = {};
                unsigned long a = 0, b = 0, o = 0;
                if (std::sscanf(line, "%lx-%lx %7s %lx %*s %*s %255[^\n]", &a, &b, perm, &o, path) < 4)
                    continue;
                if (!base && std::strstr(path, "memfd:") && o == 0)
                    base = a;
                if (perm[2] == 'x' && std::strstr(path, "memfd:") && !lo)
                {
                    lo = a;
                    hi = b;
                    off = o;
                }
                if (sp >= a && sp < b)
                {
                    slo = a;
                    shi = b;
                }
            }
            std::fclose(f);
        }
        const uintptr_t* p = static_cast<const uintptr_t*>(__builtin_frame_address(0));
        const uintptr_t* end = reinterpret_cast<const uintptr_t*>(shi ? shi : reinterpret_cast<uintptr_t>(p) + 65536);
        int shown = 0;
        for (; p < end && shown < 60 && reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(__builtin_frame_address(0)) < 65536; ++p)
        {
            const uintptr_t v = *p;
            if (v >= lo && v < hi)
            {
                const int m = std::snprintf(buf, sizeof(buf), "[Sober][shutdown]   sp+0x%lx libroblox+0x%lx\n",
                                            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(__builtin_frame_address(0))),
                                            static_cast<unsigned long>(v - (base ? base : lo - off)));
                if (m > 0)
                    (void)!::write(2, buf, static_cast<size_t>(m));
                ++shown;
            }
        }
        (void)slo;

        
        
        void* frames[16];
        const int depth = ::backtrace(frames, 16);
        const char* dir = std::getenv("XDG_DATA_HOME");
        if (dir && depth > 0)
        {
            char mapsOut[512];
            std::snprintf(mapsOut, sizeof(mapsOut), "%s/shutdown_maps.txt", dir);
            if (FILE* out = std::fopen(mapsOut, "we"))
            {
                if (FILE* f = std::fopen("/proc/self/maps", "re"))
                {
                    char line[512];
                    while (std::fgets(line, sizeof(line), f))
                        if (std::strstr(line, " r-xp ") || std::strstr(line, " rwxp "))
                            std::fputs(line, out);
                    std::fclose(f);
                }
                for (int i = 0; i < depth; ++i)
                    std::fprintf(out, "frame %d %p\n", i, frames[i]);
                std::fclose(out);
            }
            for (int i = 0; i < depth; ++i)
            {
                Dl_info di{};
                const uintptr_t ra = reinterpret_cast<uintptr_t>(frames[i]);
                if (dladdr(frames[i], &di) && di.dli_fname)
                    continue;
                if (FILE* f = std::fopen("/proc/self/maps", "re"))
                {
                    char line[512];
                    while (std::fgets(line, sizeof(line), f))
                    {
                        unsigned long a = 0, b = 0;
                        if (std::sscanf(line, "%lx-%lx", &a, &b) == 2 && ra >= a && ra < b)
                        {
                            char dumpPath[512];
                            std::snprintf(dumpPath, sizeof(dumpPath), "%s/shutdown_caller_%lx.bin", dir, a);
                            if (FILE* d = std::fopen(dumpPath, "we"))
                            {
                                std::fwrite(reinterpret_cast<const void*>(a), 1, b - a, d);
                                std::fclose(d);
                            }
                            break;
                        }
                    }
                    std::fclose(f);
                }
            }
        }
    }
    errno = saved;
    return static_cast<int>(::syscall(SYS_shutdown, fd, how));
}
