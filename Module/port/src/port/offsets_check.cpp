

#include "core/roblox/offsets/client.hpp"

#include <cstddef>
#include <cstdint>

struct OrionOffsetsCheck
{
    size_t nonzero, inside, outside;
    const char* firstOutside;
};

extern "C" OrionOffsetsCheck orion_offsets_check(uintptr_t base, uintptr_t end)
{
    struct Item
    {
        const char* name;
        uintptr_t value;
    };
#define X(v) Item{#v, ClientOffsets::v}
    const Item items[] = {
        X(Print),         X(RawScheduler),      X(OpcodeLookupTable), X(AppdataInfo),         X(SingleSurfaceApp),
        X(LuaVMLoad),     X(FireMouseClick),    X(FireTouchInterest), X(FireProximityPrompt), X(TaskDefer),
        X(ScriptContextResume), X(GetScriptVMState), X(CastArgs),
    };
#undef X
    OrionOffsetsCheck r{0, 0, 0, ""};
    for (const Item& it : items)
    {
        if (it.value == 0)
            continue;
        ++r.nonzero;
        if (it.value >= base && it.value < end)
            ++r.inside;
        else if (r.outside++ == 0)
            r.firstOutside = it.name;
    }
    return r;
}
