#include "port/rva_slot.hpp"

#include "core/roblox/offsets/android_rvas.hpp"
#include "core/roblox/offsets/client.hpp"

#include <Roblox/Offsets.hpp> 

#include <cstring>

namespace sober::port
{
namespace
{
ImageRange g_image;
}

ImageRange roblox_image()
{
    return g_image;
}

BindReport bind_rvas(uintptr_t base, uintptr_t end)
{
    g_image = (base != 0 && end > base) ? ImageRange{base, end} : ImageRange{};
    BindReport r;
    for (const RvaSlot& s : rva_slots())
    {
        ++r.total;
        *s.slot = 0;
        for (const AndroidRva& a : kAndroidRvas)
        {
            if (std::strcmp(a.name, s.name) == 0)
            {
                if (a.rva != kUnset && a.rva != 0 && base != 0)
                {
                    *s.slot = base + a.rva;
                    ++r.bound;
                }
                break;
            }
        }
    }
    
    
    Offsets::Luau::LuaO_NilObject = ClientOffsets::Luau::LuaO_NilObject;
    Offsets::Luau::LuaH_DummyNode = ClientOffsets::Luau::LuaH_DummyNode;
    Offsets::Luau::Luau_Execute = ClientOffsets::Luau::Luau_Execute;
    Offsets::luaF_freeproto = ClientOffsets::luaF_freeproto;
    return r;
}
} 
