#pragma once

#include <cstdint>

namespace Offsets
{
namespace Luau
{
inline std::uintptr_t LuaO_NilObject = 0;
inline std::uintptr_t LuaH_DummyNode = 0;
inline std::uintptr_t Luau_Execute = 0; 

inline std::uintptr_t LuaD_PCall = 0;
inline std::uintptr_t F_Call = 0;
inline std::uintptr_t Lua_Resume = 0;
inline std::uintptr_t GameLuaC_Step = 0;
inline std::uintptr_t GameLuaC_FullGC = 0;
inline std::uintptr_t GameSaltedInterningFlag = 0;
inline std::uintptr_t GameLuaD_Throw = 0;
} 
inline std::uintptr_t luaF_freeproto = 0;
} 
