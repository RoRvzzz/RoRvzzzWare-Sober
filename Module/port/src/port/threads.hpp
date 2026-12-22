#pragma once

#include <cstddef>
#include <cstdint>
#include <sys/types.h>
#include <vector>

namespace sober::port
{

std::vector<pid_t> list_threads();

struct ThreadSample
{
    bool ok = false;      
    bool running = false; 
    uintptr_t pc = 0;     
    uintptr_t sp = 0;     
    long syscall = -1;    
};

ThreadSample sample_thread(pid_t tid);

void describe_address(uintptr_t addr, char* out, size_t outSize);

bool module_span(const void* addr_in_module, uintptr_t& lo, uintptr_t& hi);

bool read_self(uintptr_t addr, void* out, size_t size);
} 
