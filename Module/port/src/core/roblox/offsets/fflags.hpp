#pragma once

#include "core/roblox/offsets/client.hpp"
#include "port/rva_slot.hpp"

#include <cstdint>
#include <string>

namespace FFlagOffsets
{
inline std::string ClientVersion = "android libroblox (runtime-bound slots)";

namespace FFlagList
{
inline uintptr_t Pointer = SOBER_RVA(Pointer, "FFlagOffsets::FFlagList::Pointer", 0x8B03B58);

inline constexpr uintptr_t ToFlag = 0x30;
inline constexpr uintptr_t ToValue = 0x20;
} 

namespace FFlags
{
inline uintptr_t FallHeightToggle =
    SOBER_RVA(FallHeightToggle, "FFlagOffsets::FFlags::FallHeightToggle", 0x86EBCA0);
inline uintptr_t S2PhysicsSenderRate =
    SOBER_RVA(S2PhysicsSenderRate, "FFlagOffsets::FFlags::S2PhysicsSenderRate", 0x86BC810);
inline uintptr_t TaskSchedulerTargetFps =
    SOBER_RVA(TaskSchedulerTargetFps, "FFlagOffsets::FFlags::TaskSchedulerTargetFps", 0x86DC010);
} 
} 
