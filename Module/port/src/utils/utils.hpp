#pragma once
#include "port/seh.hpp"

#include "core/roblox/offsets/update.hpp"

#include <Windows.h>

#include <lstate.h>

namespace Utils
{
inline bool IsInGame(uintptr_t DataModel)
{
    SOBER_TRY
    {
        return DataModel && *reinterpret_cast<int64_t*>(DataModel + ClientOffsets::DataModel::PlaceId) > 0;
    }
    SOBER_EXCEPT
    {
        return false;
    }
}
} 
