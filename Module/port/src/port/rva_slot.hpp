#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sober::port
{
struct RvaSlot
{
    uintptr_t* slot;
    const char* name;      
    uintptr_t windows_rva; 
};

inline std::vector<RvaSlot>& rva_slots()
{
    static std::vector<RvaSlot> v;
    return v;
}

inline uintptr_t register_slot(uintptr_t* slot, const char* name, uintptr_t windows_rva)
{
    rva_slots().push_back({slot, name, windows_rva});
    return 0;
}

struct BindReport
{
    size_t total = 0;
    size_t bound = 0;
};

BindReport bind_rvas(uintptr_t base, uintptr_t end);

struct ImageRange
{
    uintptr_t base = 0;
    uintptr_t end = 0;
    bool contains(uintptr_t a) const
    {
        return base != 0 && a >= base && a < end;
    }
};

ImageRange roblox_image();
} 

#define SOBER_RVA(var, qname, winrva) ::sober::port::register_slot(&(var), qname, winrva)
