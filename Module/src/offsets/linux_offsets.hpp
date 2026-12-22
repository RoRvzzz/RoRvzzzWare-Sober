#pragma once

#include <cstdint>

namespace sober::offsets
{

inline constexpr uintptr_t kUnset = UINTPTR_MAX;

inline constexpr bool is_set(uintptr_t rva)
{
    return rva != kUnset && rva != 0;
}

namespace build
{
inline constexpr const char* Target = "libroblox.so (Android x86-64)";

inline constexpr const char* Version = "2.748.0.1527";
inline constexpr const char* GnuBuildId = "00ce2627eafafafe6257fdf5a544879fa2da7424";
inline constexpr const char* Sha256 = "ca6822c705888047e066bb9cfbb883cf316cc75a324680aff0cbd2b554771ab4";
} 

namespace verified
{

inline constexpr uintptr_t WaitingHybridScriptsJobCtor = 0x22D56A2;

inline constexpr uintptr_t WaitingHybridScriptsJobVtable = 0x6CD9358;
inline constexpr uintptr_t WaitingHybridScriptsJobVtableSymbol = 0x6CD9348; 
inline constexpr uintptr_t WaitingHybridScriptsJobTypeinfo = 0x6CD93A8;     

inline constexpr uintptr_t WhsjStepSlot = 9;
inline constexpr uintptr_t WhsjStepFn = 0x24FD180; 

inline constexpr uintptr_t RawScheduler = 0x77380F8;
inline constexpr uintptr_t RawSchedulerGuard = 0x7738100;
inline constexpr uintptr_t TaskSchedulerCtor = 0x201CC5E;
inline constexpr uintptr_t TaskSchedulerAllocSize = 0x230; 

inline constexpr uintptr_t DataModelVtable = 0x6EE66A0;

inline constexpr uintptr_t Luau_Load = 0x23BEC4A;
inline constexpr uintptr_t LuaD_rawrunprotected = 0x22C9DF6;

inline constexpr uintptr_t Lua_resume = 0x23C505E;

inline constexpr uintptr_t Luau_Execute = 0x23C5318;
inline constexpr uintptr_t Luau_ExecuteNormal = 0x33F40D7;
inline constexpr uintptr_t Luau_ExecuteSingleStep = 0x33ED7B5;

namespace layout
{

inline constexpr uintptr_t LuaState_SingleStep = 0x6;

inline constexpr uintptr_t TaskScheduler_JobsBegin = 0xD0;
inline constexpr uintptr_t TaskScheduler_JobsEnd = 0xD8;
inline constexpr uintptr_t TaskScheduler_JobStride = 0x10;

inline constexpr uintptr_t DataModelJob_DataModel = 0x188;
} 

namespace anchor_strings
{
inline constexpr uintptr_t WaitingHybridScriptsJob = 0x22FEA5;
} 
} 

namespace stale_2749
{

inline constexpr uintptr_t RawScheduler = 0x783C8B8;
inline constexpr uintptr_t RawSchedulerGuard = 0x783C8C0;
inline constexpr uintptr_t TaskSchedulerCtor = 0x2062F9E;

inline constexpr uintptr_t Luau_Load = 0x23FC8A8;

inline constexpr uintptr_t Luau_Execute = 0x2402F32;
inline constexpr uintptr_t Luau_ExecuteNormal = 0x34425DB;
inline constexpr uintptr_t Luau_ExecuteSingleStep = 0x343BE19;

inline constexpr uintptr_t LuaD_throw = 0x27FF1D8;
inline constexpr uintptr_t LuaD_rawrunprotected = 0x230A1EC;
inline constexpr uintptr_t Lua_resume = 0x2402C8C;

inline constexpr uintptr_t Lua_yield = 0x4580F5B;

inline constexpr uintptr_t Task_Synchronize = 0x456A39A;
inline constexpr uintptr_t Task_Desynchronize = 0x456A538;

inline constexpr uintptr_t IdentityTlsDescriptor = 0x7241168;
inline constexpr uintptr_t IdentityTlsGet = 0x2C3FC80;

namespace layout
{
inline constexpr uintptr_t TaskScheduler_JobsBegin = 0xD0; 
inline constexpr uintptr_t TaskScheduler_JobsEnd = 0xD8;
inline constexpr uintptr_t TaskScheduler_JobStride = 0x10;
inline constexpr uintptr_t DataModelJob_DataModel = 0x188;      
inline constexpr uintptr_t WhsjScriptContext = 0x1B0;           
inline constexpr uintptr_t DataModel_InstanceSubobject = 0x1F0; 
inline constexpr uintptr_t DataModel_WeakThisPtr = 0x1F8;       
inline constexpr uintptr_t LuaState_SingleStep = 0x5;           
inline constexpr uintptr_t TaskScheduler_InFlightCondition = 0x120; 
} 

namespace anchor_strings
{

inline constexpr uintptr_t TaskDeferReentrancy = 0x3CECD9; 
inline constexpr uintptr_t StackOverflowFmt = 0x23193D;    
inline constexpr uintptr_t NotEnoughMemory = 0x28A27E;     
inline constexpr uintptr_t LoadstringRobloxScript = 0x31F56F;
} 
} 

namespace pending
{

inline constexpr uintptr_t FakeDataModelPointer = kUnset;

inline constexpr uintptr_t TaskDefer = kUnset;

inline constexpr uintptr_t IdentityPtr = kUnset;
inline constexpr uintptr_t GetCapabilities = kUnset; 

inline constexpr uintptr_t ScriptContext_DataModel = kUnset;
} 
} 
