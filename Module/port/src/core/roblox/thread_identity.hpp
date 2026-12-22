#pragma once

#include <cstdint>
#include <mutex>
#include <unordered_map>

struct lua_State;

namespace ThreadIdentity
{
inline std::mutex& Mutex()
{
    static std::mutex m;
    return m;
}
inline std::unordered_map<const lua_State*, int>& Table()
{
    static std::unordered_map<const lua_State*, int> t;
    return t;
}
inline void Set(const lua_State* L, int identity)
{
    if (!L)
        return;
    std::lock_guard<std::mutex> lk(Mutex());
    Table()[L] = identity;
}

inline int Get(const lua_State* L, int fallback)
{
    if (!L)
        return fallback;
    std::lock_guard<std::mutex> lk(Mutex());
    const auto it = Table().find(L);
    return it == Table().end() ? fallback : it->second;
}
} 
