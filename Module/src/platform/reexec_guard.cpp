

#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

extern char** environ;

namespace
{
constexpr char kMarkerKey[] = "SOBER_MODULE_STAGE2=";
constexpr char kMarker[] = "SOBER_MODULE_STAGE2=1";
constexpr char kPreloadKey[] = "LD_PRELOAD=";
constexpr char kTrapLib[] = "libloader.so";
constexpr size_t kMaxEnv = 2048; 

char g_preload_entry[1024]; 
int g_preload_fd = -1;      
bool g_stage1_armed = false;
bool g_stage2_scrubbed = false;
bool g_stage_checked = false;
bool g_is_stage2 = false;
bool g_debug_checked = false;
std::atomic_flag g_exec_lock = ATOMIC_FLAG_INIT;

void say(const char* msg)
{
    const char prefix[] = "[Sober][Guard] ";
    (void)!write(2, prefix, sizeof(prefix) - 1);
    (void)!write(2, msg, std::strlen(msg));
    (void)!write(2, "\n", 1);
}

bool starts_with(const char* s, const char* p)
{
    return std::strncmp(s, p, std::strlen(p)) == 0;
}

bool ends_with(const char* s, const char* suffix)
{
    const size_t a = std::strlen(s), b = std::strlen(suffix);
    return a >= b && std::strcmp(s + a - b, suffix) == 0;
}

long raw6(long nr, long a0, long a1, long a2, long a3, long a4)
{
    register long r10 asm("r10") = a3;
    register long r8 asm("r8") = a4;
    long ret;
    asm volatile("syscall"
                 : "=a"(ret)
                 : "0"(nr), "D"(a0), "S"(a1), "d"(a2), "r"(r10), "r"(r8)
                 : "rcx", "r11", "memory");
    return ret;
}

char* env_lookup(const char* key)
{
    if (!key || !environ)
        return nullptr;
    const size_t n = std::strlen(key);
    for (char** e = environ; *e; ++e)
        if (std::strncmp(*e, key, n) == 0 && (*e)[n] == '=')
            return *e + n + 1;
    return nullptr;
}

void check_stage()
{
    if (g_stage_checked)
        return;
    g_stage_checked = true;
    const char* m = env_lookup("SOBER_MODULE_STAGE2");
    g_is_stage2 = m && m[0] == '1';
}

void stage2_scrub()
{
    if (g_stage2_scrubbed || !environ)
        return;
    g_stage2_scrubbed = true;
    size_t w = 0;
    for (size_t r = 0; environ[r]; ++r)
    {
        char* e = environ[r];
        if (starts_with(e, kPreloadKey))
        {
            std::memcpy(e, "SBR_PRELOD", 10); 
            continue;
        }
        if (starts_with(e, kMarkerKey))
            continue;
        environ[w++] = e;
    }
    environ[w] = nullptr;
    say("stage 2: LD_PRELOAD scrubbed from environment");
}

struct Range
{
    unsigned long start;
    unsigned long end;
};

constexpr int kMaxRanges = 16;

int collect_ranges(Range* out)
{
    int count = 0;
    const int fd = static_cast<int>(raw6(SYS_openat, AT_FDCWD, reinterpret_cast<long>("/proc/self/maps"), O_RDONLY | O_CLOEXEC, 0, 0));
    if (fd < 0)
        return 0;
    char buf[8192];
    size_t carry = 0;
    long got;
    while ((got = raw6(SYS_read, fd, reinterpret_cast<long>(buf + carry), static_cast<long>(sizeof(buf) - 1 - carry), 0, 0)) > 0)
    {
        const size_t len = carry + static_cast<size_t>(got);
        buf[len] = 0;
        char* line = buf;
        char* nl;
        while ((nl = std::strchr(line, '\n')))
        {
            *nl = 0;
            
            char* p = line;
            const unsigned long a = std::strtoul(p, &p, 16);
            const unsigned long e = (*p == '-') ? std::strtoul(p + 1, &p, 16) : 0;
            while (*p == ' ') ++p;
            const bool exec = p[0] && p[1] && p[2] == 'x';
            int fields = 0; 
            while (*p && fields < 4)
            {
                while (*p && *p != ' ') ++p;
                while (*p == ' ') ++p;
                ++fields;
            }
            const bool anon = *p == 0;
            const bool loader = *p && ends_with(p, kTrapLib);
            if (exec && e > a && (anon || loader) && count < kMaxRanges)
                out[count++] = Range{a, e};
            line = nl + 1;
        }
        carry = len - static_cast<size_t>(line - buf);
        std::memmove(buf, line, carry);
        if (carry >= sizeof(buf) - 1)
            carry = 0; 
    }
    raw6(SYS_close, fd, 0, 0, 0, 0);
    return count;
}

void on_sigsys(int, siginfo_t* si, void* ctx)
{
    auto* uc = static_cast<ucontext_t*>(ctx);
    greg_t* g = uc->uc_mcontext.gregs;
    const int saved_errno = errno;

    const bool is_execve = si->si_syscall == SYS_execve;
    const bool is_execveat = si->si_syscall == SYS_execveat;
    if (si->si_code != 1   || (!is_execve && !is_execveat))
    {
        g[REG_RAX] = -ENOSYS;
        return;
    }

    while (g_exec_lock.test_and_set(std::memory_order_acquire)) {}

    auto* const* envp = reinterpret_cast<char* const*>(is_execve ? g[REG_RDX] : g[REG_R10]);
    char* newenv[kMaxEnv + 3];
    size_t n = 0;
    bool overflow = false;
    for (size_t i = 0; envp && envp[i]; ++i)
    {
        if (starts_with(envp[i], kPreloadKey) || starts_with(envp[i], kMarkerKey))
            continue;
        if (n >= kMaxEnv)
        {
            overflow = true;
            break;
        }
        newenv[n++] = envp[i];
    }
    newenv[n++] = g_preload_entry;
    newenv[n++] = const_cast<char*>(kMarker);
    newenv[n] = nullptr;

    char* const* use_env = overflow ? envp : newenv;
    say(overflow ? "env too large; restart without module" : "libloader restart trapped; re-adding LD_PRELOAD");

    if (g_preload_fd >= 0 && raw6(SYS_fcntl, g_preload_fd, F_SETFD, 0, 0, 0) < 0)
        say("preload fd is gone (fcntl failed); module will not load after restart");

    long ret;
    if (is_execve)
        ret = raw6(SYS_execve, g[REG_RDI], g[REG_RSI], reinterpret_cast<long>(use_env), 0, 0);
    else
        ret = raw6(SYS_execveat, g[REG_RDI], g[REG_RSI], g[REG_RDX], reinterpret_cast<long>(use_env), g[REG_R8]);

    
    g_exec_lock.clear(std::memory_order_release);
    g[REG_RAX] = ret;
    errno = saved_errno;
}

bool install_filter(const Range* ranges, int count)
{
    constexpr unsigned ip_lo = offsetof(seccomp_data, instruction_pointer);
    constexpr unsigned ip_hi = ip_lo + 4;
    sock_filter prog[6 + 6 * kMaxRanges + 1];
    int n = 0;
    prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch));
    const int allow_at = 6 + 6 * count; 
    prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 0, static_cast<__u8>(allow_at - 2));
    prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr));
    prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_execve, 1, 0);
    prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_execveat, 0, static_cast<__u8>(allow_at - 5));
    prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ip_lo); 
    for (int i = 0; i < count; ++i)
    {
        const __u32 hi = static_cast<__u32>(ranges[i].start >> 32);
        const __u32 lo_s = static_cast<__u32>(ranges[i].start);
        const __u32 lo_e = static_cast<__u32>(ranges[i].end);
        const bool same_hi = static_cast<__u32>((ranges[i].end - 1) >> 32) == hi;
        
        prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ip_hi);
        prog[n++] = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, same_hi ? hi : 0xFFFFFFFFu, 0, 4);
        prog[n++] = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ip_lo);
        prog[n++] = BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, lo_s, 0, 2);
        prog[n++] = BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, lo_e, 1, 0);
        prog[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP);
    }
    prog[n++] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    sock_fprog fprog{static_cast<unsigned short>(n), prog};

    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
        return false;
    return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) == 0;
}

void stage1_arm()
{
    if (g_stage1_armed)
        return;
    g_stage1_armed = true;

    const char* v = env_lookup("LD_PRELOAD");
    if (!v || !*v || std::strlen(v) + sizeof(kPreloadKey) > sizeof(g_preload_entry))
    {
        say("LD_PRELOAD missing or too long; not armed");
        return;
    }
    std::memcpy(g_preload_entry, kPreloadKey, sizeof(kPreloadKey) - 1);
    std::memcpy(g_preload_entry + sizeof(kPreloadKey) - 1, v, std::strlen(v) + 1);

    const char fdpfx[] = "/proc/self/fd/";
    if (starts_with(v, fdpfx))
    {
        char* end = nullptr;
        const long fd = std::strtol(v + sizeof(fdpfx) - 1, &end, 10);
        if (end && *end == '\0' && fd >= 0 && fd < 65536)
            g_preload_fd = static_cast<int>(fd);
    }

    Range ranges[kMaxRanges];
    const int count = collect_ranges(ranges);
    if (count == 0)
    {
        say("no anonymous/libloader executable mappings found; not armed");
        return;
    }

    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_sigsys;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGSYS, &sa, nullptr) != 0)
    {
        say("sigaction(SIGSYS) failed; not armed");
        return;
    }
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGSYS);
    pthread_sigmask(SIG_UNBLOCK, &set, nullptr);

    if (!install_filter(ranges, count))
    {
        say("seccomp filter install failed; restart will drop the module");
        return;
    }

    char buf[96];
    std::snprintf(buf, sizeof(buf), "armed: trapping exec from %d anon/libloader exec range(s)", count);
    say(buf);
}

void on_fatal(int sig, siginfo_t* si, void* ctx)
{
    auto* uc = static_cast<ucontext_t*>(ctx);
    const unsigned long rip = static_cast<unsigned long>(uc->uc_mcontext.gregs[REG_RIP]);
    Dl_info di{};
    dladdr(reinterpret_cast<void*>(rip), &di);
    char buf[512];
    const int n = std::snprintf(buf, sizeof(buf), "[Sober][Guard] signal %d addr=%p rip=0x%lx in %s+0x%lx\n", sig,
                                si->si_addr, rip, di.dli_fname ? di.dli_fname : "?",
                                di.dli_fbase ? rip - reinterpret_cast<unsigned long>(di.dli_fbase) : 0ul);
    if (n > 0)
        (void)!write(2, buf, static_cast<size_t>(n));
    signal(sig, SIG_DFL);
    raise(sig);
}

void maybe_debug_handlers()
{
    if (g_debug_checked)
        return;
    g_debug_checked = true;
    const char* d = env_lookup("SOBER_GUARD_DEBUG");
    if (!d || d[0] != '1')
        return;
    struct sigaction sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fatal;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    sigaction(SIGILL, &sa, nullptr);
}

void on_early_call()
{
    check_stage();
    maybe_debug_handlers();
    if (g_is_stage2)
        stage2_scrub();
}
} 

extern "C" __attribute__((visibility("default"))) void sober_reexec_guard_arm()
{
    on_early_call(); 
}

extern "C" __attribute__((visibility("default"))) char* getenv(const char* key)
{
    on_early_call();
    return env_lookup(key);
}

extern "C" __attribute__((visibility("default"))) char* secure_getenv(const char* key)
{
    on_early_call();
    if (getauxval(AT_SECURE))
        return nullptr;
    return env_lookup(key);
}

extern "C" __attribute__((visibility("default"))) ssize_t readlink(const char* path, char* buf, size_t len)
{
    on_early_call();
    if (!g_is_stage2 && std::strcmp(path, "/proc/self/exe") == 0)
        stage1_arm();
    const long r = raw6(SYS_readlinkat, AT_FDCWD, reinterpret_cast<long>(path), reinterpret_cast<long>(buf),
                        static_cast<long>(len), 0);
    if (r < 0)
    {
        errno = static_cast<int>(-r);
        return -1;
    }
    return static_cast<ssize_t>(r);
}
