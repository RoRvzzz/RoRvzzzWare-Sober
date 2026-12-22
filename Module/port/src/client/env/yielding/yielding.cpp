#include "port/seh.hpp"
#include "client/env/yielding/yielding.hpp"

#include "core/diagnostics/log.hpp"
#include "core/roblox/offsets/update.hpp"
#include "core/globals.hpp"
#include "core/scheduler/scheduler.hpp"

#include <lgc.h>
#include <lualib.h>

static void SehInvoke(const std::function<void()>& fn)
{
    SOBER_TRY
    {
        fn();
    }
    SOBER_EXCEPT
    {
        LOGF("Yielding", "Resume callback raised signal %d", ::sober::port::seh_last_signal());
    }
}

void Yielding::RunYield()
{
    
    
    
    static ULONGLONG s_lastForcedGc = GetTickCount64();
    const ULONGLONG now = GetTickCount64();
    if (now - s_lastForcedGc >= 3000 && Shared::ExploitThread && Shared::ExploitThread->global)
    {
        auto* g = Shared::ExploitThread->global;
        
        if (g->GCthreshold != SIZE_MAX)
        {
            s_lastForcedGc = now;
            const ULONGLONG start = GetTickCount64();
            lua_gc(Shared::ExploitThread, LUA_GCSTEP, 32);
            const ULONGLONG took = GetTickCount64() - start;
            if (took >= 50)
                LOGF("Yielding", "periodic GC took %llu ms", took);
        }
    }
    std::queue<std::function<void()>> batch;
    {
        std::lock_guard<std::mutex> lock(Shared::YieldQueueMutex);
        if (Shared::YieldQueue.empty())
            return;
        batch.swap(Shared::YieldQueue);
    }

    while (!batch.empty())
    {
        SehInvoke(batch.front());
        batch.pop();
    }
}

int Yielding::YieldExecution(lua_State* L, const std::function<Yielded()>& YieldingClosure)
{
    const uint64_t Generation = Shared::StateGeneration.load();
    
    
    const uintptr_t ScriptContext = task_scheduler::GetScriptContext(Shared::LastDataModel);
    if (!ScriptContext)
        luaL_error(L, "cannot yield without the active ScriptContext");
    lua_pushthread(L);
    int YieldedThreadRef = lua_ref(L, -1);
    lua_pop(L, 1);

    std::thread(
        [=]
        {
            Yielded ResumeFunction = YieldingClosure();
            if (Generation != Shared::StateGeneration.load())
                return;

            {
                std::lock_guard<std::mutex> lock(Shared::YieldQueueMutex);
                Shared::YieldQueue.emplace(
                    [=]() -> void
                    {
                        if (Generation != Shared::StateGeneration.load())
                            return;
                        RBX::LiveThreadRef YieldingLuaThreadObject{};
                        YieldingLuaThreadObject.thread = L;
                        YieldingLuaThreadObject.thread_ref = YieldedThreadRef;
                        RBX::LiveThreadRef* YieldingLuaThread = &YieldingLuaThreadObject;

                        RBX::debugger_result_t YieldState{};

                        
                        
                        
                        
                        
                        int Results = 0;
                        SOBER_TRY
                        {
                            Results = ResumeFunction(L);
                        }
                        SOBER_EXCEPT
                        {
                            LOGF("Yielding", "Resume body raised signal %d; resuming with error", ::sober::port::seh_last_signal());
                            lua_pushstring(L, "yielding: resume callback raised a native exception");
                            Results = 1;
                        }

                        Roblox::ScriptContextResume(ScriptContext + Offsets::ExtraSpace::ScriptContextToResume,
                                                    &YieldState, &YieldingLuaThread, Results, false, nullptr);

                        lua_unref(L, YieldedThreadRef);
                    });
            }
        })
        .detach();

    return lua_yield(L, NULL);
}
