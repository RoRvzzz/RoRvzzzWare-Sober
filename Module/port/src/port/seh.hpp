#pragma once

#include <cstdint>
#include <csetjmp>
#include <signal.h>

namespace sober::port
{
struct SehScope
{
    sigjmp_buf env;
    SehScope* prev;
    volatile int fault_signal;
    SehScope();
    ~SehScope();
};

void seh_install();

int seh_last_signal();

struct SehFaultInfo
{
    uintptr_t pc = 0;
    uintptr_t sp = 0;
    int nstack = 0;
    uintptr_t stack[16]{};
    uintptr_t rbx = 0, rsi = 0, rdi = 0;
    bool objOk = false;   
    uint64_t obj[8]{};
};
const SehFaultInfo& seh_last_fault();

using FaultFilter = bool (*)(int sig, siginfo_t* info, void* uc);
bool seh_add_filter(FaultFilter filter);
} 

#define SOBER_TRY if (::sober::port::SehScope sober_seh_scope_; sigsetjmp(sober_seh_scope_.env, 1) == 0)
#define SOBER_EXCEPT else
