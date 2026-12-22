#include "core/roblox/thread_identity.hpp"
#include <atomic>
#include <dlfcn.h>
#include "port/seh.hpp"
#include "core/scheduler/scheduler.hpp"

#include "client/env/env.hpp"
#include "client/env/libs/actor/actor.hpp"
#include "client/env/libs/closures/closures.hpp"
#include "client/env/libs/drawing/drawing.hpp"
#include "client/env/libs/drawing/helpers/immediate.hpp"
#include "client/env/libs/luaui/luaui.hpp"
#include "client/env/libs/misc/misc.hpp"
#include "client/env/libs/oth/oth.hpp"
#include "client/env/libs/raknet/raknet.hpp"
#include "client/env/libs/reflection/reflection.hpp"
#include "client/env/libs/signals/signals.hpp"
#include "client/env/libs/websocket/websocket.hpp"
#include "client/env/yielding/yielding.hpp"
#include "core/autoexec/autoexec.hpp"
#include "core/diagnostics/log.hpp"
#include "core/execution/execution.hpp"
#include "core/features/feature_gates.hpp"
#include "core/globals.hpp"
#include "core/instances/instance_manager.hpp"
#include "core/roblox/security/xorstr.hpp"
#include "renderer/ui/ui.hpp"
#include "utils/utils.hpp"

#include <Windows.h>

#include "port/rva_slot.hpp"
#include "port/threads.hpp"

#include <signal.h>
#include <ucontext.h>
#include <imgui.h>
#include <imgui/addons/TextEditor.h>
#include <imgui/addons/imgui_notify.h>
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include <chrono>
#include <exception>
#include <string>
#include <thread>

namespace
{
thread_local std::string LastSchedulerError;
thread_local const char* InitializationPhase = "not started";

void ReportSchedulerError(const char* Message)
{
    if (LastSchedulerError == Message)
        return;

    LastSchedulerError = Message;
    LOGF("TaskScheduler", "%s", Message);
}

static std::atomic<int> g_skippedExecuteFaults{0};
static std::atomic<bool> g_crashShieldInstalled{false};

static bool IsExecutableAddress(uintptr_t Address)
{
    MEMORY_BASIC_INFORMATION Mbi{};
    if (!VirtualQuery(reinterpret_cast<void*>(Address), &Mbi, sizeof(Mbi)) || Mbi.State != MEM_COMMIT)
        return false;
    const DWORD Protect = Mbi.Protect;
    return (Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

static bool SkipExecuteFault(int Sig, siginfo_t* Info, void* Uc)
{
    if (Sig != SIGSEGV || !Info || !Uc)
        return false;
    auto* Ctx = static_cast<ucontext_t*>(Uc);
    greg_t* G = Ctx->uc_mcontext.gregs;
    const uintptr_t Target = reinterpret_cast<uintptr_t>(Info->si_addr);
    if (static_cast<uintptr_t>(G[REG_RIP]) != Target)
        return false;
    if (g_skippedExecuteFaults.load(std::memory_order_relaxed) > 512)
        return false;

    uintptr_t ReturnAddress = 0;
    if (!::sober::port::read_self(static_cast<uintptr_t>(G[REG_RSP]), &ReturnAddress, sizeof(ReturnAddress)))
        return false;
    if (!::sober::port::roblox_image().contains(ReturnAddress))
        return false;

    g_skippedExecuteFaults.fetch_add(1, std::memory_order_relaxed);
    G[REG_RIP] = static_cast<greg_t>(ReturnAddress);
    G[REG_RSP] += static_cast<greg_t>(sizeof(uintptr_t));
    G[REG_RAX] = 0;
    return true;
}
} 

void task_scheduler::SetProtoCapabilities(Proto* Root, uintptr_t* Capabilities)
{
    if (!Root)
        return;

    std::vector<Proto*> Pending{Root};
    while (!Pending.empty())
    {
        Proto* Current = Pending.back();
        Pending.pop_back();
        if (!Current)
            continue;

        Current->userdata = Capabilities;
        if (Current->sizep < 0 || Current->sizep > 100000 || (!Current->p && Current->sizep != 0))
            continue;

        for (int Index = 0; Index < Current->sizep; ++Index)
            if (Current->p[Index])
                Pending.push_back(Current->p[Index]);
    }
}

void task_scheduler::SetThreadCapabilities(lua_State* L, int Level, uintptr_t Capabilities)
{
    if (!L || !L->userdata)
        return;

    
    
    L->userdata->Capabilities = Capabilities;
    ThreadIdentity::Set(L, Level);
}

void task_scheduler::SetIdentity(lua_State* Thread, int Identity, bool IsInstance)
{
    if (!Thread)
    {
        return;
    }
    if (!Thread->userdata)
    {
        return;
    }

    RobloxExtraSpace* basedData = reinterpret_cast<RobloxExtraSpace*>(Thread->userdata);
    ThreadIdentity::Set(Thread, Identity);
    basedData->Capabilities = Roblox::GetCapabilities(&Identity);

    if (IsInstance)
    {
        try
        {
            uintptr_t IdentityPointer = *reinterpret_cast<uintptr_t*>(Offsets::RobloxThread::IdentityPtr);
            if (!IdentityPointer || IdentityPointer > 0xFFFFFFFFFFFF)
            {
                return;
            }
            uintptr_t IdentityStructure = Roblox::GetIdentityStruct(IdentityPointer);
            if (!IdentityStructure)
            {
                return;
            }
            *reinterpret_cast<int32_t*>(IdentityStructure) = Identity;
            *reinterpret_cast<uintptr_t*>(IdentityStructure + Offsets::Capabilities::Capabilities) =
                Roblox::GetCapabilities(&Identity);
        }
        catch (...)
        {
        }
    }
}

inline bool CheckMemory(uintptr_t address); 

static uintptr_t FindGameDataModelFromJobs()
{
    SOBER_TRY
    {
        const uintptr_t ts = *reinterpret_cast<uintptr_t*>(Offsets::Scheduler::TaskScheduler);
        if (!ts)
            return 0;
        const uintptr_t b = *reinterpret_cast<uintptr_t*>(ts + Offsets::Scheduler::JobStart);
        const uintptr_t e = *reinterpret_cast<uintptr_t*>(ts + Offsets::Scheduler::JobEnd);
        constexpr uintptr_t Stride = ClientOffsets::jobs_offsets::stride;
        if (!b || e <= b || (e - b) % Stride != 0 || (e - b) / Stride > 4096)
            return 0;
        for (uintptr_t c = b; c < e; c += Stride)
        {
            const uintptr_t job = *reinterpret_cast<uintptr_t*>(c);
            if (!job || !CheckMemory(job + 0x190))
                continue;
            const uintptr_t n = job + Offsets::Scheduler::JobTypeName;
            const uint8_t tag = *reinterpret_cast<const uint8_t*>(n);
            if (!(tag & 1) || *reinterpret_cast<const size_t*>(n + 8) != 23)
                continue;
            const char* str = *reinterpret_cast<const char* const*>(n + 16);
            if (!str || !CheckMemory(reinterpret_cast<uintptr_t>(str) + 23) || memcmp(str, "WaitingHybridScriptsJob", 23))
                continue;
            const uintptr_t dm = *reinterpret_cast<uintptr_t*>(job + 0x188); 
            if (dm && CheckMemory(dm + ClientOffsets::DataModel::PlaceId + 8) &&
                *reinterpret_cast<const int64_t*>(dm + ClientOffsets::DataModel::PlaceId) > 0)
                return dm;
        }
        return 0;
    }
    SOBER_EXCEPT
    {
        return 0;
    }
}

uintptr_t task_scheduler::GetDataModel()
{
    if (const uintptr_t dm = FindGameDataModelFromJobs())
        return dm;
    
    if (!Offsets::DataModel::FakeDataModelPointer)
    {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true))
            LOGF("TaskScheduler", "FakeDataModelPointer is unset (android_rvas.hpp); scheduler idle");
        return 0;
    }
    SOBER_TRY
    {
        uintptr_t FakeDataModel = *reinterpret_cast<uintptr_t*>(Offsets::DataModel::FakeDataModelPointer);
        if (!FakeDataModel)
            return 0;
        
        
        
        if (Offsets::DataModel::FakeDataModelToDataModel == 0)
        {
            const uintptr_t ctrl = *reinterpret_cast<uintptr_t*>(Offsets::DataModel::FakeDataModelPointer + 8);
            if (!ctrl || *reinterpret_cast<const int64_t*>(ctrl + 8) < 0)
                return 0;
            return FakeDataModel;
        }
        return *reinterpret_cast<uintptr_t*>(FakeDataModel + Offsets::DataModel::FakeDataModelToDataModel);
    }
    SOBER_EXCEPT
    {
        return 0;
    }
}

static bool SameDataModel(uintptr_t Owner, uintptr_t DataModel)
{
    const uintptr_t Sub = ClientOffsets::DataModel::InstanceSubobject;
    return Owner && DataModel && (Owner == DataModel || Owner == DataModel + Sub || Owner + Sub == DataModel);
}

uintptr_t task_scheduler::GetScriptContext(uintptr_t DataModel)
{
    if (!DataModel)
        return 0;
    SOBER_TRY
    {
        const auto lookup = [DataModel]()
        { return task_scheduler::GetJobByTypeName("WaitingHybridScriptsJob", DataModel); };
        const uintptr_t Job = lookup();
        if (!Job)
        {
            ReportSchedulerError("ScriptContext lookup: waiting hybrid job is missing");
            return 0;
        }
        const uintptr_t Context = *reinterpret_cast<uintptr_t*>(Job + ClientOffsets::jobs_offsets::scriptContext);
        if (!Context)
        {
            ReportSchedulerError("ScriptContext lookup: job context is null");
            return 0;
        }
        const uintptr_t ContextDataModel =
            *reinterpret_cast<uintptr_t*>(Context + ClientOffsets::ScriptContext::DataModel);
        if (!SameDataModel(ContextDataModel, DataModel))
        {
            char Message[256]{};
            snprintf(Message, sizeof(Message),
                     "ScriptContext DataModel mismatch: job=%p context=%p contextDataModel=%p expected=%p",
                     reinterpret_cast<void*>(Job), reinterpret_cast<void*>(Context),
                     reinterpret_cast<void*>(ContextDataModel), reinterpret_cast<void*>(DataModel));
            ReportSchedulerError(Message);
            return 0;
        }
        return Context;
    }
    SOBER_EXCEPT
    {
        ReportSchedulerError("ScriptContext lookup raised a memory exception");
        return 0;
    }
}

inline bool CheckMemory(uintptr_t address)
{
    if (address < 0x10000 || address > 0x7FFFFFFFFFFF)
        return false;

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(reinterpret_cast<void*>(address), &mbi, sizeof(mbi)) == 0)
        return false;

    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD) || mbi.State != MEM_COMMIT)
        return false;

    return true;
}

inline lua_State* GetLuaStateForInstance(uintptr_t sc)
{
    if (!sc)
        return nullptr;
    SOBER_TRY
    {
        uintptr_t identity = 2;
        uintptr_t script = 0;
        lua_State* state = Roblox::GetLuaStateForInstance(sc, &identity, &script);
        if (!state || !CheckMemory(reinterpret_cast<uintptr_t>(state)) || state->tt != LUA_TTHREAD || !state->global)
            return nullptr;
        return state;
    }
    SOBER_EXCEPT
    {
        return nullptr;
    }
}

int OrionCallGameProtected(lua_State* L, lua_CFunction f, const char* name);
extern "C" int orion_native_pass(lua_State* L, lua_CFunction original);
static lua_CFunction g_OriginalRequireFunction = nullptr;
static uintptr_t g_RequireScriptContext = 0;

static int ScopedRequireDispatch(lua_State* L)
{
    const bool FromExecutor = L && L->userdata && ThreadIdentity::Get(L, L->userdata->Capabilities == Shared::MaxCapabilities ? 8 : 2) >= 8;
    if (!FromExecutor && g_OriginalRequireFunction)
        return orion_native_pass(L, g_OriginalRequireFunction);

    BOOLEAN* Bypass = nullptr;
    BOOLEAN Previous = FALSE;
    if (FromExecutor && g_RequireScriptContext && CheckMemory(g_RequireScriptContext))
    {
        Bypass = reinterpret_cast<BOOLEAN*>(g_RequireScriptContext + Offsets::ExtraSpace::RequireBypass);
        Previous = *Bypass;
        *Bypass = TRUE;
    }

    
    
    int Results = 0;
    if (g_OriginalRequireFunction)
    {
        try
        {
            Results = OrionCallGameProtected(L, g_OriginalRequireFunction, "require");
        }
        catch (...)
        {
            if (Bypass)
                *Bypass = Previous;
            throw;
        }
    }

    if (Bypass)
        *Bypass = Previous;
    return Results;
}

static void InstallScopedRequire(lua_State* L)
{
    if (!L || !L->gt)
        return;

    g_RequireScriptContext = task_scheduler::GetScriptContext(Shared::LastDataModel);

    const int Top = lua_gettop(L);
    lua_getglobal(L, "require");
    if (lua_isfunction(L, -1))
    {
        Closure* Require = clvalue(luaA_toobject(L, -1));
        if (Require && Require->isC && Require->c.f != ScopedRequireDispatch)
        {
            g_OriginalRequireFunction = Require->c.f;
            Require->c.f = ScopedRequireDispatch;
        }
    }
    lua_settop(L, Top);
}

lua_State* task_scheduler::GetLuaState(uintptr_t ScriptContext, uintptr_t Identity, uintptr_t Script)
{
    if (Script && ScriptContext && ClientOffsets::ScriptContext::GetFacet && ClientOffsets::ScriptContext::GetActorVmSlot)
    {
        using GetFacetT = uintptr_t (*)(uintptr_t);
        using GetActorSlotT = uintptr_t (*)(uintptr_t, uintptr_t*, uintptr_t*);
        const uintptr_t facet = reinterpret_cast<GetFacetT>(ClientOffsets::ScriptContext::GetFacet)(ScriptContext);
        if (facet)
        {
            const uintptr_t slot =
                reinterpret_cast<GetActorSlotT>(ClientOffsets::ScriptContext::GetActorVmSlot)(facet, &Identity, &Script);
            if (slot)
            {
                const uintptr_t enc = slot + 648;
                const uint32_t lo = static_cast<uint32_t>(enc) ^ *reinterpret_cast<const uint32_t*>(enc);
                const uint32_t hi = static_cast<uint32_t>(enc) ^ *reinterpret_cast<const uint32_t*>(enc + 4);
                auto* actorState = reinterpret_cast<lua_State*>(static_cast<uintptr_t>(lo) |
                                                               (static_cast<uintptr_t>(hi) << 32));
                if (actorState)
                    return actorState;
            }
        }
    }
    return Roblox::GetLuaStateForInstance(ScriptContext, &Identity, &Script);
}

static bool IsGameLoaded(uintptr_t Datamodel)
{
    if (!Datamodel)
        return 0;
    SOBER_TRY
    {
        return *reinterpret_cast<int64_t*>(Datamodel + ClientOffsets::DataModel::PlaceId) > 0;
    }
    SOBER_EXCEPT
    {
        return 0;
    }
}

static void InvokeExecutionCallback(const Execution::ResultCallback& Callback, const Execution::Result& Result)
{
    if (!Callback)
        return;
    try
    {
        Callback(Result);
    }
    catch (...)
    {
    }
}

static void DrainExecutionQueue(lua_State* L)
{
    std::vector<std::string> PendingSource;
    std::vector<Shared::CompiledExecutionRequest> PendingBytecode;
    {
        std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
        if (!L || (Shared::ExecutionRequests.empty() && Shared::CompiledExecutionRequests.empty()))
            return;

        PendingSource.swap(Shared::ExecutionRequests);
        PendingBytecode.swap(Shared::CompiledExecutionRequests);
    }

    std::vector<std::pair<Execution::ResultCallback, Execution::Result>> Completions;
    Completions.reserve(PendingBytecode.size());
    for (auto& Request : PendingBytecode)
    {
        if (Request.Bytecode.empty())
            continue;
        if (!Request.Callback)
        {
            Execution::ExecuteBytecode(L, Request.Bytecode);
        }
        else
        {
            Execution::Result Result = Execution::ExecuteBytecodeDetailed(L, Request.Bytecode);
            Completions.emplace_back(std::move(Request.Callback), std::move(Result));
        }
    }
    for (std::string& Script : PendingSource)
    {
        if (!Script.empty())
            Execution::ExecuteScript(L, std::move(Script));
    }
    for (auto& Completion : Completions)
        InvokeExecutionCallback(Completion.first, Completion.second);
}

static void RefreshInstanceSessionInfo(lua_State* L, uint64_t* outPlaceId = nullptr);

int ScriptsHandler(lua_State* L)
{
    lua_State* BoundExecutorThread = static_cast<lua_State*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!BoundExecutorThread || BoundExecutorThread != Shared::ExploitThread)
        return 0;

    static ULONGLONG s_lastSessionPollMs = 0;
    const ULONGLONG nowMs = GetTickCount64();
    if (nowMs - s_lastSessionPollMs >= 2000)
    {
        s_lastSessionPollMs = nowMs;
        const auto self = Instances::GetSelf();
        if (self.username.empty() || self.placeId == 0 || self.jobId.empty())
            RefreshInstanceSessionInfo(BoundExecutorThread, nullptr);
    }

    DrainExecutionQueue(BoundExecutorThread);

    Raknet::ProcessCallbacks(BoundExecutorThread);

    Yielding::RunYield();

    return 0;
}

static void RestoreJobVtableSafely()
{
    SOBER_TRY
    {
        if (Shared::LastWaitingHybridScriptsJob && Shared::OriginalHybridJobVtable &&
            CheckMemory(Shared::LastWaitingHybridScriptsJob) &&
            *reinterpret_cast<uintptr_t**>(Shared::LastWaitingHybridScriptsJob) == Shared::HybridJobVtable)
        {
            *reinterpret_cast<uintptr_t**>(Shared::LastWaitingHybridScriptsJob) = Shared::OriginalHybridJobVtable;
        }
    }
    SOBER_EXCEPT
    {
    }
}

static std::mutex g_StepHookMutex;
static int g_InitExceptionCount = 0;
constexpr int kMaxInitExceptions = 3;

static std::atomic<uint64_t> g_LastStepTickMs{0};
static std::atomic<DWORD> g_StepThreadId{0};
static std::atomic<const char*> g_StepPhase{"idle"};
static std::atomic<bool> g_InStepHook{false};
static std::atomic<bool> g_WatchdogStarted{false};

static void DescribeAddress(uintptr_t addr, char* out, size_t outSize)
{
    ::sober::port::describe_address(addr, out, outSize);
}

static bool TryDumpLuaStateStack(uintptr_t cand, char* out, size_t outSize)
{
    if (!CheckMemory(cand) || !CheckMemory(cand + sizeof(lua_State)))
        return false;
    SOBER_TRY
    {
        auto* L = reinterpret_cast<lua_State*>(cand);
        if (L->tt != LUA_TTHREAD)
            return false;
        if (!L->global || !CheckMemory(reinterpret_cast<uintptr_t>(L->global)))
            return false;
        if (!L->base_ci || !L->ci || L->ci < L->base_ci || (L->ci - L->base_ci) > 512)
            return false;
        if (!CheckMemory(reinterpret_cast<uintptr_t>(L->ci)))
            return false;

        size_t pos = 0;
        pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, "L=%p depth=%td [", L, L->ci - L->base_ci));
        int frames = 0;
        for (CallInfo* ci = L->ci; ci >= L->base_ci && frames < 12 && pos + 64 < outSize; --ci, ++frames)
        {
            if (!CheckMemory(reinterpret_cast<uintptr_t>(ci)) || !ci->func ||
                !CheckMemory(reinterpret_cast<uintptr_t>(ci->func)))
                break;
            if (!ttisfunction(ci->func))
                continue;
            Closure* cl = clvalue(ci->func);
            if (!cl || !CheckMemory(reinterpret_cast<uintptr_t>(cl)))
                continue;
            if (cl->isC)
            {
                TString* dnTs = static_cast<TString*>(cl->c.debugname);
                const char* dn = (dnTs && CheckMemory(reinterpret_cast<uintptr_t>(dnTs))) ? getstr(dnTs) : "?";
                char fdesc[64]{};
                DescribeAddress(reinterpret_cast<uintptr_t>(static_cast<lua_CFunction>(cl->c.f)), fdesc, sizeof(fdesc));
                pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, "C:%s(%s) <- ", dn, fdesc));
            }
            else
            {
                Proto* p = cl->l.p;
                if (p && CheckMemory(reinterpret_cast<uintptr_t>(p)))
                {
                    TString* srcTs = static_cast<TString*>(p->source);
                    const char* src = (srcTs && CheckMemory(reinterpret_cast<uintptr_t>(srcTs))) ? getstr(srcTs) : "?";
                    TString* dnTs = static_cast<TString*>(p->debugname);
                    const char* dn = (dnTs && CheckMemory(reinterpret_cast<uintptr_t>(dnTs))) ? getstr(dnTs) : "";
                    int pc = -1;
                    Instruction* code = static_cast<Instruction*>(p->code);
                    if (ci->savedpc && code && ci->savedpc >= code && (ci->savedpc - code) < p->sizecode)
                        pc = static_cast<int>(ci->savedpc - code);
                    pos += static_cast<size_t>(
                        snprintf(out + pos, outSize - pos, "L:%s:%d(%s)@pc=%d <- ", src, p->linedefined, dn, pc));
                }
            }
        }
        if (pos + 2 < outSize)
            snprintf(out + pos, outSize - pos, "]");
        if (L->ci && L->ci->base && L->top && L->top > L->ci->base && pos + 32 < outSize)
        {
            pos = strlen(out);
            pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, " vals=["));
            int n = 0;
            for (TValue* v = L->ci->base; v < L->top && n < 10 && pos + 32 < outSize; ++v, ++n)
            {
                if (!CheckMemory(reinterpret_cast<uintptr_t>(v)))
                    break;
                if (v->tt == LUA_TNUMBER)
                    pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, "%.4g,", v->value.n));
                else if (v->tt == LUA_TSTRING && v->value.gc && CheckMemory(reinterpret_cast<uintptr_t>(v->value.gc)))
                    pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, "\"%.16s\",",
                                                        getstr(reinterpret_cast<TString*>(v->value.gc))));
                else
                    pos += static_cast<size_t>(snprintf(out + pos, outSize - pos, "t%d,", v->tt));
            }
            if (pos + 2 < outSize)
                snprintf(out + pos, outSize - pos, "]");
        }
        return true;
    }
    SOBER_EXCEPT
    {
        return false;
    }
}

static void DumpLuaStackFromStack(uintptr_t sp, pid_t tid)
{
    if (sp <= 0x10000)
        return;
    uintptr_t words[256]{};
    if (!::sober::port::read_self(sp, words, sizeof(words)))
    {
        if (!::sober::port::read_self(sp, words, 64 * sizeof(uintptr_t)))
            return;
    }
    char buf[1024]{};
    for (int s = 0; s < 256; ++s)
    {
        if (TryDumpLuaStateStack(words[s], buf, sizeof(buf)))
        {
            LOGF("Watchdog", "  LuaStack(rsp+%d) tid=%d %s", s * 8, static_cast<int>(tid), buf);
            return;
        }
    }
}

static void StartHangWatchdogOnce()
{
    if (g_WatchdogStarted.exchange(true))
        return;

    std::thread(
        []()
        {
            bool reported = false;
            while (true)
            {
                Sleep(1000);
                if (!FeatureGates::Logs() || !Shared::IsInitializedOnGame || Shared::JobStepLocked)
                {
                    reported = false;
                    continue;
                }
                const uint64_t last = g_LastStepTickMs.load(std::memory_order_acquire);
                const uint64_t now = GetTickCount64();
                if (last == 0 || now <= last)
                {
                    reported = false;
                    continue;
                }
                const uint64_t stalledMs = now - last;
                if (stalledMs < 3000)
                {
                    reported = false;
                    continue;
                }
                if (reported)
                    continue;
                reported = true;

                const DWORD tid = g_StepThreadId.load(std::memory_order_acquire);
                const char* phase = g_StepPhase.load(std::memory_order_acquire);
                const bool inHook = g_InStepHook.load(std::memory_order_acquire);

                
                
                
                auto sampleDesc = [](pid_t t, uintptr_t& pc, uintptr_t& sp, char* desc, size_t n)
                {
                    const ::sober::port::ThreadSample smp = ::sober::port::sample_thread(t);
                    if (!smp.ok)
                        return snprintf(desc, n, "unavailable"), false;
                    if (smp.running)
                        return snprintf(desc, n, "running"), false;
                    pc = smp.pc;
                    sp = smp.sp;
                    DescribeAddress(pc, desc, n);
                    return true;
                };
                uintptr_t rip = 0, rip2 = 0, rsp = 0, rsp2 = 0;
                char ripDesc[128] = "unavailable";
                char rip2Desc[128] = "unavailable";
                bool blocked1 = false, blocked2 = false;
                if (tid != 0)
                {
                    blocked1 = sampleDesc(static_cast<pid_t>(tid), rip, rsp, ripDesc, sizeof(ripDesc));
                    Sleep(200);
                    blocked2 = sampleDesc(static_cast<pid_t>(tid), rip2, rsp2, rip2Desc, sizeof(rip2Desc));
                }

                LOGF("Watchdog",
                     "HANG DETECTED (%llums): phase=%s inStepHook=%d tid=%lu pc1=0x%llX (%s) pc2=0x%llX (%s) %s "
                     "rsp=0x%llX",
                     static_cast<unsigned long long>(stalledMs), phase ? phase : "null", inHook ? 1 : 0,
                     static_cast<unsigned long>(tid), static_cast<unsigned long long>(rip), ripDesc,
                     static_cast<unsigned long long>(rip2), rip2Desc,
                     (blocked1 && blocked2 && rip == rip2) ? "[BLOCKED]" : "[SPINNING]",
                     static_cast<unsigned long long>(rsp));
                if (blocked2)
                    DumpLuaStackFromStack(rsp2, static_cast<pid_t>(tid));

                
                
                uintptr_t selfStart = 0, selfEnd = 0;
                ::sober::port::module_span(reinterpret_cast<const void*>(&DescribeAddress), selfStart, selfEnd);

                const pid_t myTid = static_cast<pid_t>(GetCurrentThreadId());
                for (pid_t t : ::sober::port::list_threads())
                {
                    if (t == myTid || t == static_cast<pid_t>(tid))
                        continue;
                    const ::sober::port::ThreadSample smp = ::sober::port::sample_thread(t);
                    if (!smp.ok)
                        continue;
                    if (smp.running)
                    {
                        LOGF("Watchdog", "  Thread tid=%d [RUNNING]", static_cast<int>(t));
                        continue;
                    }
                    char modHits[256]{};
                    size_t hitPos = 0;
                    if (selfStart && selfEnd && smp.sp > 0x10000)
                    {
                        uintptr_t words[512]{};
                        if (::sober::port::read_self(smp.sp, words, sizeof(words)) ||
                            ::sober::port::read_self(smp.sp, words, 64 * sizeof(uintptr_t)))
                        {
                            for (int s = 0; s < 512 && hitPos + 24 < sizeof(modHits); ++s)
                            {
                                if (words[s] >= selfStart && words[s] < selfEnd)
                                    hitPos += static_cast<size_t>(
                                        snprintf(modHits + hitPos, sizeof(modHits) - hitPos, "+0x%llX ",
                                                 static_cast<unsigned long long>(words[s] - selfStart)));
                            }
                        }
                    }
                    if (hitPos > 0)
                    {
                        char tDesc[128]{};
                        DescribeAddress(smp.pc, tDesc, sizeof(tDesc));
                        LOGF("Watchdog", "  Thread tid=%d pc=%s syscall=%ld moduleStack=[%s]", static_cast<int>(t),
                             tDesc, smp.syscall, modHits);
                        DumpLuaStackFromStack(smp.sp, t);
                    }
                }
            }
        })
        .detach();
}

static std::mutex g_ArmedTpMutex;
static std::vector<std::string> g_ArmedTpScripts;

void Reset()
{
    Shared::JobStepLocked = true;
    Shared::IsInitializedOnGame = false;
    g_InitExceptionCount = 0;
    Shared::StateGeneration.fetch_add(1);

    std::lock_guard<std::mutex> stepLock(g_StepHookMutex);

    RestoreJobVtableSafely();

    Websocket::teardown();
    Drawing::ResetLibraryState();
    Closures::ResetLibraryState();
    Signals::ResetLibraryState();
    Reflection::ResetLibraryState();
    Actor::ResetLibraryState();
    Miscellaneous::ResetLibraryState();
    Oth::ResetLibrary();

    Shared::ExploitThread = nullptr;
    Shared::RobloxState = nullptr;
    Shared::ScriptContext = 0;

    {
        std::lock_guard<std::mutex> lock(Shared::YieldQueueMutex);
        std::queue<std::function<void()>> empty;
        Shared::YieldQueue.swap(empty);
    }
    std::vector<Execution::ResultCallback> CancelledCallbacks;
    {
        std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
        Shared::ExecutionRequests.clear();
        for (auto& Request : Shared::CompiledExecutionRequests)
        {
            if (Request.Callback)
                CancelledCallbacks.push_back(std::move(Request.Callback));
        }
        Shared::CompiledExecutionRequests.clear();
    }
    if (!CancelledCallbacks.empty())
    {
        Execution::Result Cancelled;
        Cancelled.code = Execution::ResultCode::Cancelled;
        Cancelled.error = "Execution cancelled because the game state reset";
        for (auto& Callback : CancelledCallbacks)
            InvokeExecutionCallback(Callback, Cancelled);
    }
    {
        std::lock_guard<std::mutex> lock(g_ArmedTpMutex);
        g_ArmedTpScripts.clear();
    }
    {
        std::unique_lock<std::shared_mutex> lock(Shared::ExecutorClosuresMutex);
        Shared::ExecutorClosures.clear();
    }
    Raknet::ResetHook(false);

    
    module::core::graphics::ui::c_ui::queue_toast("Teleport Handler", "Cleanup done");
}

static int RunArmedTeleportScripts(lua_State*)
{
    std::vector<std::string> scripts;
    {
        std::lock_guard<std::mutex> lock(g_ArmedTpMutex);
        scripts.swap(g_ArmedTpScripts);
    }
    for (std::string& script : scripts)
    {
        if (!script.empty())
            task_scheduler::RequestExecution(std::move(script));
    }
    return 0;
}

static void DispatchTeleportQueue()
{
    std::vector<std::string> pendingTeleportScripts;
    {
        std::lock_guard<std::mutex> lock(Shared::TeleportQueueMutex);
        pendingTeleportScripts.swap(Shared::TeleportQueue);
    }
    if (pendingTeleportScripts.empty())
        return;

    {
        std::lock_guard<std::mutex> lock(g_ArmedTpMutex);
        for (std::string& script : pendingTeleportScripts)
        {
            if (!script.empty())
                g_ArmedTpScripts.push_back(std::move(script));
        }
        if (g_ArmedTpScripts.empty())
            return;
    }

    if (Shared::ExploitThread)
    {
        std::string dispatchGlobal = XORSTR("__orion_dispatch_tp");
        lua_pushcclosure(Shared::ExploitThread, RunArmedTeleportScripts, dispatchGlobal.c_str(), 0);
        lua_setglobal(Shared::ExploitThread, dispatchGlobal.c_str());
    }

    LOGF("TaskScheduler", "Arming %zu queued teleport script(s) for post-load dispatch", pendingTeleportScripts.size());
    task_scheduler::RequestExecution(XORSTR("if not game:IsLoaded() then game.Loaded:Wait() end\n"
                                            "local p = game:GetService('Players')\n"
                                            "local t0 = os.clock()\n"
                                            "while not p.LocalPlayer and (os.clock() - t0) < 10 do task.wait() end\n"
                                            "task.wait(0.25)\n"
                                            "if __orion_dispatch_tp then __orion_dispatch_tp() end"));
}

static void RefreshInstanceSessionInfo(lua_State* L, uint64_t* outPlaceId)
{
    if (!L)
        return;

    uint64_t placeId = 0;
    std::string jobId;
    std::string username;

    const int top = lua_gettop(L);
    lua_getglobal(L, "game");
    if (!lua_isnil(L, -1))
    {
        auto readField = [&](int objIdx, const char* name) -> bool
        {
            lua_pushcfunction(
                L,
                [](lua_State* S) -> int
                {
                    lua_getfield(S, 1, lua_tostring(S, 2));
                    return 1;
                },
                "__orion_session_get");
            lua_pushvalue(L, objIdx);
            lua_pushstring(L, name);
            if (lua_pcall(L, 2, 1, 0) != LUA_OK)
            {
                lua_pop(L, 1);
                return false;
            }
            return true;
        };

        const int gameIdx = lua_gettop(L);
        if (readField(gameIdx, "PlaceId"))
        {
            if (lua_isnumber(L, -1))
                placeId = static_cast<uint64_t>(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
        if (readField(gameIdx, "JobId"))
        {
            if (lua_isstring(L, -1))
                jobId = lua_tostring(L, -1);
            lua_pop(L, 1);
        }
        if (readField(gameIdx, "Players"))
        {
            if (!lua_isnil(L, -1))
            {
                const int playersIdx = lua_gettop(L);
                if (readField(playersIdx, "LocalPlayer"))
                {
                    if (!lua_isnil(L, -1))
                    {
                        const int lpIdx = lua_gettop(L);
                        if (readField(lpIdx, "Name"))
                        {
                            if (lua_isstring(L, -1))
                                username = lua_tostring(L, -1);
                            lua_pop(L, 1);
                        }
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_settop(L, top);

    if (outPlaceId)
        *outPlaceId = placeId;
    Instances::UpdateSelfSession(username, placeId, jobId);
}

static bool InitializeGameImpl()
{
    if (Shared::IsInitializedOnGame)
        return true;

    if (!g_crashShieldInstalled.exchange(true))
        ::sober::port::seh_add_filter(SkipExecuteFault);

    InitializationPhase = "ScriptContext lookup";
    uintptr_t ScriptContext = task_scheduler::GetScriptContext(Shared::LastDataModel);

    if (!ScriptContext)
        return false;
    InitializationPhase = "native Lua state lookup";
    lua_State* MainThread = nullptr;
    SOBER_TRY
    {
        MainThread = GetLuaStateForInstance(ScriptContext);
    }
    SOBER_EXCEPT
    {
        return false;
    }

    if (!MainThread)
    {
        ReportSchedulerError("Native Lua state lookup returned no valid thread");
        return false;
    }

    Shared::RobloxState = MainThread;

    
    SOBER_TRY
    {
        const auto* ud = reinterpret_cast<const uint64_t*>(MainThread->userdata);
        if (ud && CheckMemory(reinterpret_cast<uintptr_t>(ud) + 0xC0))
        {
            char line[1024];
            int o = std::snprintf(line, sizeof(line), "main thread extra space %p:", static_cast<const void*>(ud));
            for (int i = 0; i < 24 && o < static_cast<int>(sizeof(line)) - 32; ++i)
                o += std::snprintf(line + o, sizeof(line) - o, " +%02x=%llx", i * 8, static_cast<unsigned long long>(ud[i]));
            LOGF("TaskScheduler", "%s", line);
        }
    }
    SOBER_EXCEPT
    {
    }

    Shared::RobloxState = reinterpret_cast<lua_State*>(MainThread);
    if (!Shared::RobloxState)
        return false;

    InitializationPhase = "sync Luau flags";
    SyncClientLuauFlags();

    InitializationPhase = "lua_newthread";
    Shared::ExploitThread = lua_newthread(Shared::RobloxState);
    if (!Shared::ExploitThread)
    {
        ReportSchedulerError("lua_newthread returned null");
        return false;
    }
    
    
    
    {
        static int s_exploitThreadRef = LUA_NOREF;
        if (s_exploitThreadRef != LUA_NOREF && s_exploitThreadRef != LUA_REFNIL)
            lua_unref(Shared::RobloxState, s_exploitThreadRef);
        s_exploitThreadRef = lua_ref(Shared::RobloxState, -1);
        lua_pop(Shared::RobloxState, 1);
        LOGF("TaskScheduler", "Exploit thread %p pinned (registry ref %d)", static_cast<void*>(Shared::ExploitThread),
             s_exploitThreadRef);
    }

    InitializationPhase = "sandbox thread";
    luaL_sandboxthread(Shared::ExploitThread);
    task_scheduler::SetThreadCapabilities(Shared::ExploitThread, 8, MaxCapabilities);
    InitializationPhase = "environment initialization";
    Environment->initalizeEnvironment(Shared::ExploitThread);

    InitializationPhase = "scoped require hook";
    InstallScopedRequire(Shared::ExploitThread);

    Shared::IsInitializedOnGame = true;
    g_InitExceptionCount = 0;
    LastSchedulerError.clear();
    LOGF("TaskScheduler", "Execution initialized: context=%p main=%p executor=%p",
         reinterpret_cast<void*>(ScriptContext), MainThread, Shared::ExploitThread);

    DispatchTeleportQueue();

    uint64_t currentPlaceId = 0;
    RefreshInstanceSessionInfo(Shared::ExploitThread, &currentPlaceId);

    
    
    AutoExec::RunForCurrentGame(currentPlaceId);

    return true;
}

static void ReportLastFaultLocation()
{
    const auto& f = ::sober::port::seh_last_fault();
    const auto image = ::sober::port::roblox_image();
    std::string line = "fault pc/stack:";
    auto add = [&](uintptr_t a) {
        char b[96];
        Dl_info di{};
        if (image.contains(a))
            std::snprintf(b, sizeof(b), " roblox+0x%llx", static_cast<unsigned long long>(a - image.base));
        else if (dladdr(reinterpret_cast<void*>(a), &di) && di.dli_fname)
        {
            const char* slash = std::strrchr(di.dli_fname, '/');
            std::snprintf(b, sizeof(b), " %s+0x%llx", slash ? slash + 1 : di.dli_fname,
                          static_cast<unsigned long long>(a - reinterpret_cast<uintptr_t>(di.dli_fbase)));
        }
        else
            std::snprintf(b, sizeof(b), " %p", reinterpret_cast<void*>(a));
        line += b;
    };
    add(f.pc);
    line += " |";
    for (int i = 0; i < f.nstack; ++i)
        add(f.stack[i]);
    ReportSchedulerError(line.c_str());

    
    char regs[160];
    std::snprintf(regs, sizeof(regs), "fault regs: rbx=%p rsi=%p rdi=%p", reinterpret_cast<void*>(f.rbx),
                  reinterpret_cast<void*>(f.rsi), reinterpret_cast<void*>(f.rdi));
    ReportSchedulerError(regs);
    if (f.objOk)
    {
        std::string o = "fault [rbx]:";
        for (int i = 0; i < 8; ++i)
        {
            char b[40];
            std::snprintf(b, sizeof(b), " +%02x=%llx", i * 8, static_cast<unsigned long long>(f.obj[i]));
            o += b;
        }
        line = "fault [rbx] code refs:";
        for (int i = 1; i < 8; ++i)
            add(f.obj[i]);
        ReportSchedulerError(o.c_str());
        ReportSchedulerError(line.c_str());
    }
}

static bool InitializeGame()
{
    SOBER_TRY
    {
        return InitializeGameImpl();
    }
    SOBER_EXCEPT
    {
        Shared::IsInitializedOnGame = false;
        Shared::RobloxState = nullptr;
        Shared::ExploitThread = nullptr;
        ++g_InitExceptionCount;
        char Message[256]{};
        if (g_InitExceptionCount >= kMaxInitExceptions)
        {
            Shared::JobStepLocked = true;
            snprintf(Message, sizeof(Message),
                     "Initialization fault (signal %d) during %s (%d/%d) — locking step hook to stop retries",
                     ::sober::port::seh_last_signal(), InitializationPhase, g_InitExceptionCount, kMaxInitExceptions);
        }
        else
        {
            snprintf(Message, sizeof(Message), "Initialization fault (signal %d) during %s (%d/%d)", ::sober::port::seh_last_signal(),
                     InitializationPhase, g_InitExceptionCount, kMaxInitExceptions);
        }
        ReportSchedulerError(Message);
        ReportLastFaultLocation();
        return false;
    }
}

static bool ExecuteGameImpl()
{
    g_StepPhase.store("DrainExecutionQueue", std::memory_order_release);
    DrainExecutionQueue(Shared::ExploitThread);

    
    
    g_StepPhase.store("RunPendingCallbacks", std::memory_order_release);
    module::core::graphics::ui::c_ui::run_pending_callbacks(Shared::ExploitThread);

    
    Luaui::run_on_render(Shared::ExploitThread);

    g_StepPhase.store("DrawingImmediate::Render", std::memory_order_release);
    DrawingImmediate::Render(Shared::ExploitThread);
    g_StepPhase.store("Raknet", std::memory_order_release);
    if (FeatureGates::RaknetEnabled())
    {
        if (!Raknet::hooked)
        {
            if (uintptr_t peerJob = task_scheduler::GetJobByTypeName(ClientOffsets::RakNet::JobNameSend, 0))
                Raknet::InitializeHook(peerJob);
        }
        if (Raknet::NeedsDiagScan())
            Raknet::DiagScan(Shared::ExploitThread,
                             task_scheduler::GetJobByTypeName(ClientOffsets::RakNet::JobNameRecv, 0));
        Raknet::ProcessCallbacks(Shared::ExploitThread);
    }
    g_StepPhase.store("Yielding::RunYield", std::memory_order_release);
    Yielding::RunYield();
    g_StepPhase.store("ExecuteGameImpl_done", std::memory_order_release);
    return true;
}

static bool ExecuteGame()
{
    SOBER_TRY
    {
        return ExecuteGameImpl();
    }
    SOBER_EXCEPT
    {
        ReportSchedulerError("Script dispatch raised a memory exception");
        return false;
    }
}

static void ReportUncaughtLuaError(bool initPass)
{
    
    const char* msg = nullptr;
    for (lua_State* L : {Shared::ExploitThread, Shared::RobloxState})
    {
        SOBER_TRY
        {
            if (L && L->top > L->base && ttisstring(L->top - 1))
            {
                msg = svalue(L->top - 1);
                break;
            }
        }
        SOBER_EXCEPT
        {
        }
    }
    char Message[512]{};
    std::snprintf(Message, sizeof(Message), "Uncaught Lua error during %s (%s): %s", initPass ? InitializationPhase : "execution",
                  initPass ? "init" : "exec", msg ? msg : "(no message on stack)");
    ReportSchedulerError(Message);
    if (initPass)
    {
        Shared::IsInitializedOnGame = false;
        Shared::RobloxState = nullptr;
        Shared::ExploitThread = nullptr;
        if (++g_InitExceptionCount >= kMaxInitExceptions)
            Shared::JobStepLocked = true;
    }
}

extern "C" void orion_prof_add(int slot, uint64_t ns);
extern "C" bool orion_prof_enabled();

static uintptr_t stepHookImpl(uintptr_t Job, uintptr_t Stats);

static uintptr_t stepHook(uintptr_t Job, uintptr_t Stats)
{
    if (!orion_prof_enabled())
        return stepHookImpl(Job, Stats);
    timespec t0{}, t1{};
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const uintptr_t r = stepHookImpl(Job, Stats);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    orion_prof_add(1, static_cast<uint64_t>((t1.tv_sec - t0.tv_sec) * 1000000000LL + (t1.tv_nsec - t0.tv_nsec)));
    return r;
}

static uintptr_t stepHookImpl(uintptr_t Job, uintptr_t Stats)
{
    if (!Shared::OriginalStepFunction)
        return 0;

    g_StepThreadId.store(GetCurrentThreadId(), std::memory_order_release);
    g_LastStepTickMs.store(GetTickCount64(), std::memory_order_release);
    g_InStepHook.store(true, std::memory_order_release);

    if (!Shared::JobStepLocked)
    {
        g_StepPhase.store("wait_StepHookMutex", std::memory_order_release);
        std::lock_guard<std::mutex> stepLock(g_StepHookMutex);
        if (!Shared::JobStepLocked)
        {
            
            
            
            const bool initPass = !Shared::IsInitializedOnGame;
            try
            {
                if (initPass)
                {
                    g_StepPhase.store("InitializeGame", std::memory_order_release);
                    InitializeGame();
                }
                else
                {
                    ExecuteGame();
                }
            }
            catch (...)
            {
                ReportUncaughtLuaError(initPass);
            }
        }
    }

    g_StepPhase.store("OriginalStepFunction", std::memory_order_release);
    g_InStepHook.store(false, std::memory_order_release);
    const uintptr_t res = Shared::OriginalStepFunction(Job, Stats);
    g_LastStepTickMs.store(GetTickCount64(), std::memory_order_release);
    g_StepPhase.store("between_steps", std::memory_order_release);
    return res;
}

static void LogWaitDiagnostics(uintptr_t DataModel)
{
    SOBER_TRY
    {
        const auto image = ::sober::port::roblox_image();
        const uintptr_t slot = Offsets::DataModel::FakeDataModelPointer;
        const uintptr_t raw = slot && CheckMemory(slot) ? *reinterpret_cast<uintptr_t*>(slot) : 0;
        long long p0 = -1, p1 = -1;
        uintptr_t vt = 0;
        if (DataModel && CheckMemory(DataModel + 0x2A0))
        {
            vt = *reinterpret_cast<uintptr_t*>(DataModel);
            p0 = *reinterpret_cast<int64_t*>(DataModel + 0xA0);
            p1 = *reinterpret_cast<int64_t*>(DataModel + 0x1F0 + 0xA0);
        }
        LOGF("TaskScheduler", "wait: fakeSlot=%p raw=%p dm=%p dmVtableRva=0x%llx placeId@A0=%lld @290=%lld",
             reinterpret_cast<void*>(slot), reinterpret_cast<void*>(raw), reinterpret_cast<void*>(DataModel),
             static_cast<unsigned long long>(vt ? vt - image.base : 0), p0, p1);
        const uintptr_t ts = *reinterpret_cast<uintptr_t*>(Offsets::Scheduler::TaskScheduler);
        if (!ts)
            return;
        const uintptr_t b = *reinterpret_cast<uintptr_t*>(ts + Offsets::Scheduler::JobStart);
        const uintptr_t e = *reinterpret_cast<uintptr_t*>(ts + Offsets::Scheduler::JobEnd);
        if (!b || e <= b || (e - b) / ClientOffsets::jobs_offsets::stride > 512)
            return;
        std::string names;
        for (uintptr_t c = b; c < e; c += ClientOffsets::jobs_offsets::stride)
        {
            const uintptr_t job = *reinterpret_cast<uintptr_t*>(c);
            if (!job || !CheckMemory(job + 0x200))
                continue;
            const uintptr_t n = job + Offsets::Scheduler::JobTypeName;
            const uint8_t tag = *reinterpret_cast<const uint8_t*>(n);
            const size_t len = (tag & 1) ? *reinterpret_cast<const size_t*>(n + 8) : (tag >> 1);
            const char* str = (tag & 1) ? *reinterpret_cast<const char* const*>(n + 16) : reinterpret_cast<const char*>(n + 1);
            if (len == 0 || len > 64 || !CheckMemory(reinterpret_cast<uintptr_t>(str) + len))
                continue;
            names.append(str, len);
            names += " ";
            if (len == 23 && !memcmp(str, "WaitingHybridScriptsJob", 23))
            {
                
                const uintptr_t jdm = *reinterpret_cast<uintptr_t*>(job + 0x188);
                if (jdm && CheckMemory(jdm + 0x400))
                {
                    char line[1024];
                    int o = std::snprintf(line, sizeof(line), "dm=%p:", reinterpret_cast<void*>(jdm));
                    for (uintptr_t off = 0x370; off < 0x380; off += 8) 
                    {
                        const int64_t v = *reinterpret_cast<const int64_t*>(jdm + off);
                        o += std::snprintf(line + o, sizeof(line) - o, " +%llx=%lld",
                                               static_cast<unsigned long long>(off), static_cast<long long>(v));
                    }
                    LOGF("TaskScheduler", "wait: %s", line);
                }
            }
        }
        LOGF("TaskScheduler", "wait: %zu jobs: %s", static_cast<size_t>((e - b) / ClientOffsets::jobs_offsets::stride),
             names.c_str());
    }
    SOBER_EXCEPT
    {
        LOGF("TaskScheduler", "wait: diagnostics faulted");
    }
}

void task_scheduler::TeleportHandler()
{
    StartHangWatchdogOnce();
    constexpr size_t kJobVtableSlots = ClientOffsets::jobs_offsets::vtable_slots;
    constexpr size_t kStepSlot = ClientOffsets::jobs_offsets::step_slot;

    while (true)
    {
        LOGF("TaskScheduler", "Waiting for a loaded DataModel");
        Shared::IsInitializedOnGame = false;

        uintptr_t DataModel = task_scheduler::GetDataModel();
        for (int waited = 0; !IsGameLoaded(DataModel); ++waited)
        {
            if (waited % 50 == 0)
                LogWaitDiagnostics(DataModel);
            Sleep(100);
            DataModel = task_scheduler::GetDataModel();
        }

        Shared::LastDataModel = DataModel;

        uintptr_t GameWHSJ = 0;
        LOGF("TaskScheduler", "Loaded DataModel=%p; waiting for hybrid script job",
             reinterpret_cast<void*>(Shared::LastDataModel));
        while (!(GameWHSJ = task_scheduler::GetJobByTypeName("WaitingHybridScriptsJob", Shared::LastDataModel)))
        {
            if (task_scheduler::GetDataModel() != Shared::LastDataModel || !IsGameLoaded(Shared::LastDataModel))
                break;
            Sleep(50);
        }

        if (!GameWHSJ)
        {
            Reset();
            Shared::LastDataModel = 0;
            continue;
        }

        Shared::LastWaitingHybridScriptsJob = GameWHSJ;
        LOGF("TaskScheduler", "Hybrid script job=%p", reinterpret_cast<void*>(GameWHSJ));

        const auto jobVFtable = *reinterpret_cast<uintptr_t**>(Shared::LastWaitingHybridScriptsJob);
        
        
        {
            const uintptr_t jobDataModel = CheckMemory(GameWHSJ + 0x188) ? *reinterpret_cast<uintptr_t*>(GameWHSJ + 0x188) : 0;
            const uintptr_t step = CheckMemory(reinterpret_cast<uintptr_t>(jobVFtable + kStepSlot)) ? jobVFtable[kStepSlot] : 0;
            const auto image = ::sober::port::roblox_image();
            LOGF("TaskScheduler", "WHSJ vtable=%p (rva 0x%llx) step=%p (rva 0x%llx) jobDataModel=%p %s placeId=%lld",
                 reinterpret_cast<void*>(jobVFtable),
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(jobVFtable) - image.base),
                 reinterpret_cast<void*>(step), static_cast<unsigned long long>(step - image.base),
                 reinterpret_cast<void*>(jobDataModel), jobDataModel == Shared::LastDataModel ? "(match)" : "(MISMATCH)",
                 static_cast<long long>(*reinterpret_cast<int64_t*>(Shared::LastDataModel + ClientOffsets::DataModel::PlaceId)));
            if (!image.contains(step))
            {
                ReportSchedulerError("WHSJ step slot does not point into libroblox; not hooking");
                Reset();
                Shared::LastDataModel = 0;
                Sleep(1000);
                continue;
            }
        }
        if (Shared::HybridJobVtable == nullptr || Shared::OriginalHybridJobVtable != jobVFtable)
        {
            
            
            constexpr size_t kHeader = 2;
            auto* block = new uintptr_t[kHeader + kJobVtableSlots]{};
            for (size_t i = 0; i < kHeader + kJobVtableSlots; ++i)
            {
                const uintptr_t* src = jobVFtable - kHeader + i;
                if (!CheckMemory(reinterpret_cast<uintptr_t>(src)))
                    break;
                block[i] = *src;
            }
            uintptr_t* newVFtable = block + kHeader;

            Shared::OriginalHybridJobVtable = jobVFtable;
            Shared::OriginalStepFunction = reinterpret_cast<Shared::JobStep_t>(jobVFtable[kStepSlot]);
            newVFtable[kStepSlot] = reinterpret_cast<uintptr_t>(&stepHook);

            
            Shared::HybridJobVtable = newVFtable;
        }

        Shared::JobStepLocked = false;

        *reinterpret_cast<uintptr_t**>(Shared::LastWaitingHybridScriptsJob) =
            static_cast<uintptr_t*>(Shared::HybridJobVtable);
        LOGF("TaskScheduler", "Installed job step callback; original=%p", Shared::OriginalStepFunction);

        
        
        
        
        int lookupMisses = 0;
        while (true)
        {
            uintptr_t currentDatamodel = task_scheduler::GetDataModel();

            if (currentDatamodel != Shared::LastDataModel || !IsGameLoaded(currentDatamodel))
            {
                const bool otherDataModel = currentDatamodel != 0 && currentDatamodel != Shared::LastDataModel;
                bool oldGameAlive = false;
                if (!otherDataModel && Shared::LastWaitingHybridScriptsJob && CheckMemory(Shared::LastWaitingHybridScriptsJob))
                {
                    const auto vptr = *reinterpret_cast<uintptr_t* const*>(Shared::LastWaitingHybridScriptsJob);
                    oldGameAlive = vptr == static_cast<uintptr_t*>(Shared::HybridJobVtable) && IsGameLoaded(Shared::LastDataModel);
                }
                if (oldGameAlive)
                {
                    if (lookupMisses++ == 0)
                        LOGF("TaskScheduler", "DataModel lookup miss (got %p); hooked job and old DataModel %p still live - keeping state",
                             reinterpret_cast<void*>(currentDatamodel), reinterpret_cast<void*>(Shared::LastDataModel));
                    Sleep(10);
                    continue;
                }
                LOGF("TaskScheduler", "DataModel changed/left (old=%p new=%p, %s, %d lookup misses before); resetting",
                     reinterpret_cast<void*>(Shared::LastDataModel), reinterpret_cast<void*>(currentDatamodel),
                     otherDataModel ? "different DataModel" : "old game gone", lookupMisses);
                Reset();
                Shared::LastDataModel = 0;
                Shared::LastWaitingHybridScriptsJob = 0;
                break;
            }

            if (lookupMisses)
            {
                LOGF("TaskScheduler", "DataModel lookup recovered after %d misses", lookupMisses);
                lookupMisses = 0;
            }
            Sleep(10);
        }
    }
}

void task_scheduler::RequestExecution(std::string Script)
{
    if (Script.empty())
        return;

    
    const uint64_t gen = Shared::StateGeneration.load(std::memory_order_acquire);
    std::thread(
        [src = std::move(Script), gen]() mutable
        {
            std::string bytecode = Execution::CompileScript(std::move(src));
            std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
            if (gen != Shared::StateGeneration.load(std::memory_order_acquire))
                return;
            Shared::CompiledExecutionRequests.push_back(Shared::CompiledExecutionRequest{std::move(bytecode), {}});
        })
        .detach();
}

void task_scheduler::RequestExecutionSync(std::string Script)
{
    if (Script.empty())
        return;

    
    
    
    
    std::string bytecode = Execution::CompileScript(std::move(Script));
    std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
    Shared::CompiledExecutionRequests.push_back(Shared::CompiledExecutionRequest{std::move(bytecode), {}});
}

void task_scheduler::RequestExecutionTracked(std::string Script, Execution::ResultCallback Callback)
{
    if (Script.empty())
    {
        Execution::Result Result;
        Result.code = Execution::ResultCode::CompileFailed;
        Result.error = "Script is empty";
        InvokeExecutionCallback(Callback, Result);
        return;
    }

    const uint64_t gen = Shared::StateGeneration.load(std::memory_order_acquire);
    std::thread(
        [src = std::move(Script), gen, callback = std::move(Callback)]() mutable
        {
            
            
            try
            {
                std::string bytecode = Execution::CompileScript(std::move(src));
                if (bytecode.empty() || static_cast<unsigned char>(bytecode[0]) == 0)
                {
                    Execution::Result Result;
                    Result.code = Execution::ResultCode::CompileFailed;
                    Result.error = bytecode.size() > 1
                                       ? bytecode.substr(1)
                                       : (bytecode.empty() ? "compiler returned empty bytecode" : "compilation failed");
                    InvokeExecutionCallback(callback, Result);
                    return;
                }

                {
                    std::lock_guard<std::mutex> lock(Shared::ExecutionRequestsMutex);
                    if (gen == Shared::StateGeneration.load(std::memory_order_acquire))
                    {
                        Shared::CompiledExecutionRequests.push_back(
                            Shared::CompiledExecutionRequest{std::move(bytecode), std::move(callback)});
                        return;
                    }
                }

                Execution::Result Result;
                Result.code = Execution::ResultCode::Cancelled;
                Result.error = "Execution cancelled because the game state reset";
                InvokeExecutionCallback(callback, Result);
            }
            catch (const std::exception& error)
            {
                Execution::Result Result;
                Result.code = Execution::ResultCode::CompileFailed;
                Result.error = std::string("compiler exception: ") + error.what();
                InvokeExecutionCallback(callback, Result);
            }
            catch (...)
            {
                Execution::Result Result;
                Result.code = Execution::ResultCode::CompileFailed;
                Result.error = "compiler raised an unknown exception";
                InvokeExecutionCallback(callback, Result);
            }
        })
        .detach();
}

uintptr_t task_scheduler::GetJobByTypeName(const std::string& TypeName, uintptr_t DataModel)
{
    SOBER_TRY
    {
        uintptr_t task_scheduler = *reinterpret_cast<uintptr_t*>(Offsets::Scheduler::TaskScheduler);

        if (!task_scheduler)
            return 0;

        uintptr_t JobsStart = *reinterpret_cast<uintptr_t*>(task_scheduler + Offsets::Scheduler::JobStart);

        uintptr_t JobsEnd = *reinterpret_cast<uintptr_t*>(task_scheduler + Offsets::Scheduler::JobEnd);

        constexpr uintptr_t Stride = ClientOffsets::jobs_offsets::stride;
        if (!JobsStart || !JobsEnd || JobsStart >= JobsEnd || (JobsEnd - JobsStart) % Stride != 0 ||
            (JobsEnd - JobsStart) / Stride > 65536)
            return 0;

        const size_t nameLen = TypeName.size();
        if (nameLen == 0 || nameLen >= 0x100)
            return 0;

        for (uintptr_t Current = JobsStart; Current < JobsEnd; Current += Stride)
        {
            uintptr_t Job = *reinterpret_cast<uintptr_t*>(Current);

            if (!Job)
                continue;

            
            
            const uintptr_t nameAddress = Job + Offsets::Scheduler::JobTypeName;
            if (!CheckMemory(nameAddress + 0x17))
                continue;
            const uint8_t tag = *reinterpret_cast<const uint8_t*>(nameAddress);
            const bool isLong = (tag & 1) != 0;
            const size_t size = isLong ? *reinterpret_cast<const size_t*>(nameAddress + 0x8) : (tag >> 1);
            if (size != nameLen)
                continue;
            const char* candidate = isLong ? *reinterpret_cast<const char* const*>(nameAddress + 0x10)
                                           : reinterpret_cast<const char*>(nameAddress + 1);
            if (candidate && CheckMemory(reinterpret_cast<uintptr_t>(candidate)) &&
                CheckMemory(reinterpret_cast<uintptr_t>(candidate) + nameLen))
            {
                if (memcmp(candidate, TypeName.c_str(), nameLen) != 0)
                    continue;
                if (DataModel)
                {
                    const uintptr_t Context =
                        *reinterpret_cast<uintptr_t*>(Job + ClientOffsets::jobs_offsets::scriptContext);
                    if (!Context || !CheckMemory(Context + ClientOffsets::ScriptContext::DataModel))
                        continue;
                    const uintptr_t Owner =
                        *reinterpret_cast<uintptr_t*>(Context + ClientOffsets::ScriptContext::DataModel);
                    if (!SameDataModel(Owner, DataModel))
                        continue;
                }
                return Job;
            }
        }

        return 0;
    }
    SOBER_EXCEPT
    {
        return 0;
    }
}

extern "C" void sober_report_null_env(void* caller1, void* caller2, lua_State* L)
{
    static std::atomic<int> s_count{0};
    if (s_count.fetch_add(1) >= 12)
        return;
    Dl_info di{};
    const char* sym = (dladdr(caller1, &di) && di.dli_sname) ? di.dli_sname : "?";
    const uintptr_t base = di.dli_fbase ? reinterpret_cast<uintptr_t>(di.dli_fbase) : 0;
    void* frames[8]{};
    const int n = __builtin_frame_address(0) ? 0 : 0;
    (void)n;
    (void)frames;
    (void)caller2;
    LOGF("VM", "C closure with NULL env: caller=%s+0x%llx (module+0x%llx) L=%p ci==base_ci:%d gt=%p", sym,
         static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(caller1) - (di.dli_saddr ? reinterpret_cast<uintptr_t>(di.dli_saddr) : 0)),
         static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(caller1) - base), static_cast<void*>(L),
         L && L->ci == L->base_ci ? 1 : 0, L ? static_cast<void*>(L->gt) : nullptr);

    
    if (!L)
        return;
    const auto image = ::sober::port::roblox_image();
    int depth = 0;
    for (CallInfo* ci = L->ci; ci && ci > L->base_ci && depth < 6; --ci, ++depth)
    {
        if (!ci->func || ttype(ci->func) != LUA_TFUNCTION)
        {
            LOGF("VM", "  ci[%d] func not a function (tt=%d)", depth, ci->func ? ttype(ci->func) : -1);
            continue;
        }
        Closure* cl = clvalue(ci->func);
        if (cl->isC)
        {
            const uintptr_t f = reinterpret_cast<uintptr_t>(static_cast<lua_CFunction>(cl->c.f));
            Dl_info fi{};
            if (image.contains(f))
                LOGF("VM", "  ci[%d] C cl=%p env=%p f=roblox+0x%llx", depth, static_cast<void*>(cl), static_cast<void*>(cl->env),
                     static_cast<unsigned long long>(f - image.base));
            else if (dladdr(reinterpret_cast<void*>(f), &fi) && fi.dli_fbase)
                LOGF("VM", "  ci[%d] C cl=%p env=%p f=%s module+0x%llx", depth, static_cast<void*>(cl), static_cast<void*>(cl->env),
                     fi.dli_sname ? fi.dli_sname : "?", static_cast<unsigned long long>(f - reinterpret_cast<uintptr_t>(fi.dli_fbase)));
            else
                LOGF("VM", "  ci[%d] C cl=%p env=%p f=%p", depth, static_cast<void*>(cl), static_cast<void*>(cl->env), reinterpret_cast<void*>(f));
        }
        else
        {
            const Proto* pr = cl->l.p;
            LOGF("VM", "  ci[%d] Lua cl=%p env=%p source=%s line=%d", depth, static_cast<void*>(cl), static_cast<void*>(cl->env),
                 pr && pr->source ? getstr(pr->source) : "?", pr ? pr->linedefined : -1);
        }
    }
}
