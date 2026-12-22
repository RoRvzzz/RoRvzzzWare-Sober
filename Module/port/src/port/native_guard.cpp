

#include <climits>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <mutex>
#include <sys/mman.h>
#include <unordered_map>

struct lua_State;
typedef int (*lua_CFunction)(lua_State* L);
typedef int (*lua_Continuation)(lua_State* L, int status);

#include "Roblox/Offsets.hpp"
#include "port/lazy_fn.hpp"
#include "port/rva_slot.hpp"

#include <string>

extern "C" void orion_native_push_message(lua_State* L, const char* msg);

namespace
{
constexpr int kNativeRaise = INT_MIN + 0x61;
constexpr int kNativePass = INT_MIN + 0x62;
thread_local int t_guardDepth = 0;
thread_local void* t_passTarget = nullptr;
struct DepthScope
{
    DepthScope() { ++t_guardDepth; }
    ~DepthScope() { --t_guardDepth; }
};
constexpr size_t kSlot = 96;
constexpr size_t kRegion = 4u << 20; 

std::mutex g_mu;
uint8_t* g_region = nullptr;
size_t g_used = 0;
std::unordered_map<void*, void*> g_thunks[2];
void* g_selfBase = nullptr;
} 

struct NativeResult
{
    int64_t r;
    void* target;
};

extern "C" NativeResult orion_native_guard(lua_State* L, lua_CFunction impl)
{
    try
    {
        DepthScope depth;
        const int r = impl(L);
        if (r == kNativePass && t_passTarget)
        {
            void* target = t_passTarget;
            t_passTarget = nullptr;
            return {kNativePass, target};
        }
        return {r == kNativeRaise ? kNativeRaise + 2 : r, nullptr};
    }
    catch (const sober::port::UnboundGameFunction& e)
    {
        
        orion_native_push_message(L, e.what());
        return {kNativeRaise, nullptr};
    }
    catch (...)
    {
        return {kNativeRaise, nullptr};
    }
}

extern "C" NativeResult orion_native_cont_guard(lua_State* L, lua_Continuation impl, int status)
{
    try
    {
        DepthScope depth;
        const int r = impl(L, status);
        if (r == kNativePass && t_passTarget)
        {
            void* target = t_passTarget;
            t_passTarget = nullptr;
            return {kNativePass, target};
        }
        return {r == kNativeRaise ? kNativeRaise + 2 : r, nullptr};
    }
    catch (const sober::port::UnboundGameFunction& e)
    {
        
        orion_native_push_message(L, e.what());
        return {kNativeRaise, nullptr};
    }
    catch (...)
    {
        return {kNativeRaise, nullptr};
    }
}

static bool IsModuleFunction(void* fn)
{
    if (!g_selfBase)
    {
        Dl_info self{};
        if (!dladdr(reinterpret_cast<void*>(&orion_native_guard), &self) || !self.dli_fbase)
            return false;
        g_selfBase = self.dli_fbase;
    }
    Dl_info info{};
    return dladdr(fn, &info) && info.dli_fbase == g_selfBase;
}

static bool IsModuleFunctionLocked(void* fn)
{
    std::lock_guard<std::mutex> lk(g_mu);
    return IsModuleFunction(fn);
}

static void* Emit(void* impl, int isCont, uintptr_t thrower)
{
    if (!g_region)
    {
        void* m = mmap(nullptr, kRegion, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (m == MAP_FAILED)
            return nullptr;
        g_region = static_cast<uint8_t*>(m);
    }
    if (g_used + kSlot > kRegion)
        return nullptr;

    uint8_t code[80];
    size_t n = 0;
    auto b = [&](std::initializer_list<uint8_t> bytes) {
        for (uint8_t x : bytes)
            code[n++] = x;
    };
    auto q = [&](uint64_t v) {
        std::memcpy(code + n, &v, 8);
        n += 8;
    };
    auto d = [&](uint32_t v) {
        std::memcpy(code + n, &v, 4);
        n += 4;
    };
    
    b({0x53});             
    b({0x48, 0x89, 0xfb}); 
    if (isCont)
        b({0x89, 0xf2});   
    b({0x48, 0xbe});       
    q(reinterpret_cast<uint64_t>(impl));
    b({0x48, 0xb8});       
    q(isCont ? reinterpret_cast<uint64_t>(&orion_native_cont_guard) : reinterpret_cast<uint64_t>(&orion_native_guard));
    b({0xff, 0xd0});       
    b({0x3d});             
    d(static_cast<uint32_t>(kNativeRaise));
    b({0x74, 0x0f});       
    b({0x3d});             
    d(static_cast<uint32_t>(kNativePass));
    b({0x75, 0x06});       
    b({0x48, 0x89, 0xdf}); 
    b({0x5b});             
    b({0xff, 0xe2});       
    
    b({0x5b});             
    b({0xc3});             
    
    b({0x48, 0x89, 0xdf}); 
    b({0x5b});             
    b({0xbe, 0x02, 0x00, 0x00, 0x00}); 
    b({0x48, 0xb8});       
    q(static_cast<uint64_t>(thrower));
    b({0xff, 0xe0});       
    if (n + 16 > kSlot)
        return nullptr;

    uint8_t* slot = g_region + g_used;
    const uint64_t kind = isCont ? 1 : 0;
    std::memcpy(slot, &impl, 8);
    std::memcpy(slot + 8, &kind, 8);
    std::memcpy(slot + 16, code, n);
    __builtin___clear_cache(reinterpret_cast<char*>(slot), reinterpret_cast<char*>(slot + kSlot));
    g_used += kSlot;
    return slot + 16;
}

extern "C" int orion_native_pass(lua_State* L, lua_CFunction original)
{
    if (!original)
        return 0;
    if (t_guardDepth > 0 && !IsModuleFunctionLocked(reinterpret_cast<void*>(original)))
    {
        t_passTarget = reinterpret_cast<void*>(original);
        return kNativePass;
    }
    return original(L);
}

extern "C" void* luau_native_unwrap(void* fn)
{
    const uint8_t* p = static_cast<const uint8_t*>(fn);
    const uint8_t* base = g_region;
    if (!base || p < base || p >= base + kRegion)
        return fn;
    const size_t off = static_cast<size_t>(p - base);
    if (off % kSlot != 16)
        return fn;
    void* impl = nullptr;
    std::memcpy(&impl, p - 16, 8);
    return impl;
}

extern "C" void* luau_native_wrap(void* fn, int isCont)
{
    if (!fn)
        return fn;
    const uintptr_t thrower = Offsets::Luau::GameLuaD_Throw;
    if (!thrower)
        return fn;
    if (luau_native_unwrap(fn) != fn) 
        return fn;

    std::lock_guard<std::mutex> lk(g_mu);
    if (!IsModuleFunction(fn))
        return fn;
    auto& map = g_thunks[isCont ? 1 : 0];
    auto it = map.find(fn);
    if (it != map.end())
        return it->second;
    void* thunk = Emit(fn, isCont, thrower);
    if (!thunk)
        return fn;
    map.emplace(fn, thunk);
    return thunk;
}

[[noreturn]] void sober::port::throw_unbound(const std::uintptr_t* slot)
{
    const char* name = "a game function";
    for (const auto& s : rva_slots())
        if (s.slot == slot)
        {
            name = s.name;
            break;
        }
    throw UnboundGameFunction(std::string(name) + " is not available on this build (offset not derived for Android yet)");
}
