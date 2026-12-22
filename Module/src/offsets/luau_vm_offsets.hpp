#pragma once

#include <cstdint>

namespace sober::offsets::luau_vm
{
inline constexpr uintptr_t OpcodeDecode = 0x7813E8;    
inline constexpr uintptr_t OpcodeCanonical = 0x7814E8; 
inline constexpr uintptr_t GetOpLength = 0x23BFE04;
inline constexpr uintptr_t LoadVersionCheck = 0x33E9179;
inline constexpr int BytecodeVersionMin = 3;
inline constexpr int BytecodeVersionMax = 14;
inline constexpr int TypeVersionMin = 1;
inline constexpr int TypeVersionMax = 3;

inline constexpr uintptr_t LuaO_NilObject = 0x7811D0;
inline constexpr uintptr_t LuaH_DummyNode = 0x781B78; 
inline constexpr uintptr_t LuaF_FreeProto = 0x242E0DF;
inline constexpr uintptr_t Luau_Execute = 0x23C5318;

inline constexpr uintptr_t LuaD_PCall = 0x23BFF3B;
inline constexpr uintptr_t F_Call = 0x33E4CA6;
inline constexpr uintptr_t Lua_Resume = 0x23C505E;

inline constexpr uintptr_t LuaC_Step = 0x22CF2C0;
inline constexpr uintptr_t LuaC_FullGC = 0x33E7999;

inline constexpr uintptr_t SaltedInterningFlag = 0x7146718;

inline constexpr uintptr_t LuaD_Throw = 0x27C9608;

inline constexpr uintptr_t IdentityTlsGet = 0x2C09BE0;
inline constexpr uintptr_t IdentityTlsKey = 0x713E8A8;
} 
