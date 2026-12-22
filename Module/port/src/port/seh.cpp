#include <dlfcn.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>
#include "port/seh.hpp"

#include <atomic>
#include <cstring>
#include <ucontext.h>
#include <cstdio>

namespace sober::port
{
namespace
{
thread_local SehScope* t_top = nullptr;
thread_local int t_last_signal = 0;
thread_local SehFaultInfo t_last_fault;

struct CodeRange
{
    uintptr_t lo, hi;
};
CodeRange g_code[64];
std::atomic<int> g_codeCount{0};

void load_code_ranges()
{
    if (g_codeCount.load())
        return;
    FILE* f = std::fopen("/proc/self/maps", "r");
    if (!f)
        return;
    char line[512];
    int n = 0;
    while (n < 64 && std::fgets(line, sizeof(line), f))
    {
        unsigned long lo = 0, hi = 0;
        char perms[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s", &lo, &hi, perms) == 3 && perms[2] == 'x')
            g_code[n++] = {lo, hi};
    }
    std::fclose(f);
    g_codeCount.store(n);
}

bool is_code(uintptr_t v)
{
    const int n = g_codeCount.load(std::memory_order_relaxed);
    for (int i = 0; i < n; ++i)
        if (v >= g_code[i].lo && v < g_code[i].hi)
            return true;
    return false;
}

void record_fault(void* uctx)
{
    t_last_fault = SehFaultInfo{};
    if (!uctx)
        return;
    const ucontext_t* uc = static_cast<const ucontext_t*>(uctx);
    t_last_fault.pc = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
    t_last_fault.sp = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RSP]);
    t_last_fault.rbx = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RBX]);
    t_last_fault.rsi = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RSI]);
    t_last_fault.rdi = static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RDI]);
    {
        struct iovec local{t_last_fault.obj, sizeof(t_last_fault.obj)};
        struct iovec remote{reinterpret_cast<void*>(t_last_fault.rbx), sizeof(t_last_fault.obj)};
        t_last_fault.objOk = process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(sizeof(t_last_fault.obj));
    }
    
    const uintptr_t* p = reinterpret_cast<const uintptr_t*>(t_last_fault.sp);
    for (int i = 0; i < 256 && t_last_fault.nstack < 16; ++i)
        if (is_code(p[i]))
            t_last_fault.stack[t_last_fault.nstack++] = p[i];
}
constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP};
struct sigaction g_prev[sizeof(kSignals) / sizeof(kSignals[0])];
std::atomic<bool> g_installed{false};
constexpr int kMaxFilters = 8;
std::atomic<FaultFilter> g_filters[kMaxFilters];
std::atomic<int> g_filterCount{0};

void forward(int sig, siginfo_t* info, void* uctx)
{
    for (size_t i = 0; i < sizeof(kSignals) / sizeof(kSignals[0]); ++i)
    {
        if (kSignals[i] != sig)
            continue;
        const struct sigaction& p = g_prev[i];
        if (p.sa_flags & SA_SIGINFO)
        {
            if (p.sa_sigaction)
                p.sa_sigaction(sig, info, uctx);
            return;
        }
        if (p.sa_handler == SIG_IGN)
            return;
        if (p.sa_handler == SIG_DFL || p.sa_handler == nullptr)
        {
            
            
            struct sigaction d;
            std::memset(&d, 0, sizeof(d));
            d.sa_handler = SIG_DFL;
            sigaction(sig, &d, nullptr);
            return;
        }
        p.sa_handler(sig);
        return;
    }
}

void print_mapping(const char* tag, uintptr_t a)
{
    FILE* f = std::fopen("/proc/self/maps", "r");
    if (!f)
        return;
    char line[512];
    while (std::fgets(line, sizeof(line), f))
    {
        unsigned long lo = 0, hi = 0, off = 0;
        if (std::sscanf(line, "%lx-%lx %*s %lx", &lo, &hi, &off) == 3 && a >= lo && a < hi)
        {
            std::fprintf(stderr, "[RoRvzzz-Ware][fault] %s %#lx = map %#lx+%#lx (file off %#lx): %s", tag, (unsigned long)a, lo,
                         (unsigned long)(a - lo), off, line);
            break;
        }
    }
    std::fclose(f);
}

void report_unhandled(int sig, void* uctx)
{
    if (!uctx || (sig != SIGILL && sig != SIGSEGV && sig != SIGBUS))
        return;
    record_fault(uctx);
    std::fprintf(stderr, "[RoRvzzz-Ware][fault] unhandled signal %d tid %d\n", sig, static_cast<int>(gettid()));
    print_mapping("pc", t_last_fault.pc);
    
    
    const ucontext_t* uc = static_cast<const ucontext_t*>(uctx);
    const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(uc->uc_mcontext.gregs[REG_RSP]);
    int shown = 0;
    for (int i = 0; i < 8192 && shown < 40; ++i)
    {
        uintptr_t w = 0;
        struct iovec local{&w, sizeof(w)};
        struct iovec remote{const_cast<uintptr_t*>(sp + i), sizeof(w)};
        if (process_vm_readv(getpid(), &local, 1, &remote, 1, 0) != static_cast<ssize_t>(sizeof(w)))
            break;
        if (w < 0x10000)
            continue;
        FILE* f = std::fopen("/proc/self/maps", "r");
        if (!f)
            break;
        char line[512];
        bool exec = false;
        unsigned long lo = 0, hi = 0, off = 0;
        char perms[8]{};
        while (std::fgets(line, sizeof(line), f))
            if (std::sscanf(line, "%lx-%lx %7s %lx", &lo, &hi, perms, &off) == 4 && w >= lo && w < hi)
            {
                exec = perms[2] == 'x';
                break;
            }
        std::fclose(f);
        if (!exec)
            continue;
        Dl_info di{};
        const char* nl = std::strchr(line, '\n');
        if (nl)
            *const_cast<char*>(nl) = 0;
        const char* name = std::strrchr(line, ' ');
        if (dladdr(reinterpret_cast<void*>(w), &di) && di.dli_fname && std::strstr(di.dli_fname, "libroblox_module"))
            std::fprintf(stderr, "[RoRvzzz-Ware][fault]   sp+%#x module+%#lx %s\n", i * 8,
                         static_cast<unsigned long>(w - reinterpret_cast<uintptr_t>(di.dli_fbase)), di.dli_sname ? di.dli_sname : "?");
        else
            std::fprintf(stderr, "[RoRvzzz-Ware][fault]   sp+%#x %#lx = map+%#lx (off %#lx)%s\n", i * 8, static_cast<unsigned long>(w),
                         static_cast<unsigned long>(w - lo), off, name ? name : "");
        ++shown;
    }
}

void report_trap(void* uctx)
{
    if (!uctx)
        return;
    const ucontext_t* uc = static_cast<const ucontext_t*>(uctx);
    const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(uc->uc_mcontext.gregs[REG_RSP]);
    std::fprintf(stderr, "[RoRvzzz-Ware][trap] SIGTRAP pc=%#lx; module frames on stack:\n",
                 static_cast<unsigned long>(uc->uc_mcontext.gregs[REG_RIP]));
    int shown = 0;
    for (int i = 0; i < 262144 && shown < 40; ++i)
    {
        uintptr_t w = 0;
        struct iovec local{&w, sizeof(w)};
        struct iovec remote{const_cast<uintptr_t*>(sp + i), sizeof(w)};
        if (process_vm_readv(getpid(), &local, 1, &remote, 1, 0) != static_cast<ssize_t>(sizeof(w)))
            break;
        if (!is_code(w))
            continue;
        Dl_info di{};
        if (dladdr(reinterpret_cast<void*>(w), &di) && di.dli_fname && std::strstr(di.dli_fname, "libroblox_module"))
        {
            std::fprintf(stderr, "[RoRvzzz-Ware][trap]   sp+%#x module+%#lx %s\n", i * 8,
                         static_cast<unsigned long>(w - reinterpret_cast<uintptr_t>(di.dli_fbase)),
                         di.dli_sname ? di.dli_sname : "?");
            ++shown;
        }
    }
}

void on_fault(int sig, siginfo_t* info, void* uctx)
{
    if (sig == SIGTRAP)
    {
        report_trap(uctx);
        forward(sig, info, uctx);
        return;
    }
    const int n = g_filterCount.load(std::memory_order_acquire);
    for (int i = 0; i < n && i < kMaxFilters; ++i)
    {
        const FaultFilter f = g_filters[i].load(std::memory_order_acquire);
        if (f && f(sig, info, uctx))
            return; 
    }
    SehScope* s = t_top;
    if (s != nullptr)
    {
        t_top = s->prev; 
        s->fault_signal = sig;
        t_last_signal = sig;
        record_fault(uctx);
        siglongjmp(s->env, 1);
    }
    report_unhandled(sig, uctx);
    forward(sig, info, uctx);
}
} 

SehScope::SehScope() : prev(t_top), fault_signal(0)
{
    t_top = this;
}

SehScope::~SehScope()
{
    if (t_top == this)
        t_top = prev;
}

void seh_install()
{
    bool expected = false;
    if (!g_installed.compare_exchange_strong(expected, true))
        return;
    for (size_t i = 0; i < sizeof(kSignals) / sizeof(kSignals[0]); ++i)
    {
        struct sigaction sa;
        std::memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = on_fault;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        sigaction(kSignals[i], &sa, &g_prev[i]);
    }
    load_code_ranges();
}

bool seh_add_filter(FaultFilter filter)
{
    if (!filter)
        return false;
    const int slot = g_filterCount.load(std::memory_order_acquire);
    if (slot >= kMaxFilters)
        return false;
    g_filters[slot].store(filter, std::memory_order_release);
    g_filterCount.store(slot + 1, std::memory_order_release);
    return true;
}

const SehFaultInfo& seh_last_fault()
{
    return t_last_fault;
}

int seh_last_signal()
{
    return t_last_signal;
}
} 
