#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sober::platform
{
struct ModuleRegion
{
    uintptr_t base = 0;   
    size_t size = 0;      
    uintptr_t text = 0;   
    size_t text_size = 0; 
    std::string path;     
    std::string build_id; 

    bool valid() const
    {
        return base != 0 && size != 0;
    }
};

ModuleRegion find_roblox_module();

bool read_self(uintptr_t addr, void* out, size_t len);

void debug_dump_elves();

inline uintptr_t rebase(const ModuleRegion& m, uintptr_t rva)
{
    return rva == 0 ? uintptr_t{0} : m.base + rva;
}

uintptr_t pattern_scan(const ModuleRegion& m, const char* pattern);
} 
