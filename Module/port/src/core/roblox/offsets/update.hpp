#pragma once

#include "core/roblox/offsets/client.hpp"
#include "port/lazy_fn.hpp"

#include <Roblox/Offsets.hpp> 

#include <Windows.h>

#include <cstdint>
#include <memory>
#include <string>

template <typename T> struct VMValue0
{
  private:
    T Storage;

  public:
    operator const T() const
    {
        return Storage;
    }

    void operator=(const T& Value)
    {
        Storage = Value;
    }

    const T operator->() const
    {
        return Storage;
    }

    T Get() const
    {
        return Storage;
    }

    void Set(const T& Value)
    {
        Storage = Value;
    }
};

template <typename T> struct VMValue1
{
  private:
    T Storage;

  public:
    operator const T() const
    {
        return (T)((uintptr_t)Storage - (uintptr_t)this);
    }

    void operator=(const T& Value)
    {
        Storage = (T)((uintptr_t)Value + (uintptr_t)this);
    }

    const T operator->() const
    {
        return operator const T();
    }

    T Get() const
    {
        return operator const T();
    }

    void Set(const T& Value)
    {
        operator=(Value);
    }
};

template <typename T> struct VMValue2
{
  private:
    T Storage;

  public:
    operator const T() const
    {
        return (T)((uintptr_t)this - (uintptr_t)Storage);
    }

    void operator=(const T& Value)
    {
        Storage = (T)((uintptr_t)this - (uintptr_t)Value);
    }

    const T operator->() const
    {
        return operator const T();
    }

    T Get() const
    {
        return operator const T();
    }

    void Set(const T& Value)
    {
        operator=(Value);
    }
};

template <typename T> struct VMValue3
{
  private:
    T Storage;

  public:
    operator const T() const
    {
        return (T)((uintptr_t)this ^ (uintptr_t)Storage);
    }

    void operator=(const T& Value)
    {
        Storage = (T)((uintptr_t)Value ^ (uintptr_t)this);
    }

    const T operator->() const
    {
        return operator const T();
    }

    T Get() const
    {
        return operator const T();
    }

    void Set(const T& Value)
    {
        operator=(Value);
    }
};

template <typename T> struct VMValue4
{
  private:
    T Storage;

  public:
    operator const T() const
    {
        return (T)((uintptr_t)this + (uintptr_t)Storage);
    }

    void operator=(const T& Value)
    {
        Storage = (T)((uintptr_t)Value - (uintptr_t)this);
    }

    const T operator->() const
    {
        return operator const T();
    }

    T Get() const
    {
        return operator const T();
    }

    void Set(const T& Value)
    {
        operator=(Value);
    }
};

#define PROTO_LINEINFO_ENC VMValue2
#define PROTO_LOCVARS_ENC VMValue1
#define PROTO_UPVALUES_ENC VMValue1
#define PROTO_DEBUGINSN_ENC VMValue4
#define PROTO_TYPEINFO_ENC VMValue4
#define PROTO_SOURCE_ENC VMValue3
#define PROTO_ABSLINEINFO_ENC VMValue2
#define PROTO_DEBUGNAME_ENC VMValue4
#define PROTO_USERDATA_ENC VMValue2
#define UDATA_META_ENC VMValue1
#define CLOSURE_DEBUGNAME_ENC VMValue0
#define CLOSURE_CONT_ENC VMValue2
#define TSTRING_HASH_ENC VMValue1
#define LSTATE_STACKSIZE_ENC VMValue3
#define PROTO_P_ENC VMValue0

#define proto_lineinfo PROTO_LINEINFO_ENC
#define proto_debuginsn PROTO_DEBUGINSN_ENC
#define proto_typeinfo PROTO_TYPEINFO_ENC
#define proto_abslineinfo PROTO_ABSLINEINFO_ENC
#define proto_source PROTO_SOURCE_ENC
#define proto_locvars PROTO_LOCVARS_ENC
#define proto_upvalues PROTO_UPVALUES_ENC
#define proto_debugname PROTO_DEBUGNAME_ENC
#define proto_userdata PROTO_USERDATA_ENC
#define udata_meta UDATA_META_ENC
#define closure_cont CLOSURE_CONT_ENC
#define tstring_hash TSTRING_HASH_ENC
#define lstate_stacksize LSTATE_STACKSIZE_ENC

struct lua_State;
struct YieldState;
struct YieldingLuaThread;

struct alignas(16) BytecodeSpan
{
    const char* data;
    std::size_t size;
};
static_assert(sizeof(BytecodeSpan) == 0x10);
using LuaVMLoad_t = int32_t(__fastcall*)(lua_State*, const BytecodeSpan*, const char*, int32_t);

struct LookupResult
{
    std::uint32_t index;
    std::uint8_t missing;
    std::uint8_t reserved[3];
};

namespace Offsets
{
inline const uintptr_t& Print = ClientOffsets::Print;
inline const uintptr_t& OpcodeLookupTable = ClientOffsets::OpcodeLookupTable;
inline const uintptr_t& ScriptContextResume = ClientOffsets::ScriptContextResume;
inline const uintptr_t& GetLuaStateForInstance = ClientOffsets::GetScriptVMState;
inline const uintptr_t& LuaVMLoad = ClientOffsets::LuaVMLoad;
inline const uintptr_t& luaD_throw = ClientOffsets::LuaD_throw;

inline const uintptr_t& TaskDefer = ClientOffsets::TaskDefer;

namespace reflections
{
inline const uintptr_t& CastArgs = ClientOffsets::CastArgs;
}

namespace Properties
{
inline const uintptr_t& CallbackOffsetInDescriptor = ClientOffsets::CallbackDesc::InstanceOffset;
inline const uintptr_t& CallbackOwnerOffset = ClientOffsets::CallbackChain::HolderObject;
inline const uintptr_t& CallbackFunctionOffset = ClientOffsets::CallbackChain::FunctionImpl;
inline const uintptr_t& LiveThreadRefOffset = ClientOffsets::CallbackChain::LambdaLiveRef;
inline const uintptr_t& CallbackThreadOffset = ClientOffsets::CallbackChain::LiveRefThread;
const uintptr_t LuaStateGlobalOffset = 0x20;
inline const uintptr_t& FunctionRefIdOffset = ClientOffsets::CallbackChain::LiveRefValueRef;
} 

namespace Signals
{
inline const uintptr_t& FireTouchInterest = ClientOffsets::FireTouchInterest;
inline const uintptr_t& DisconnectConnect = ClientOffsets::ConnectionDisconnect;
} 

namespace Flags
{
inline const uintptr_t& FireMouseClick = ClientOffsets::FireMouseClick;
inline const uintptr_t& FireRightMouseClick = ClientOffsets::FireRightMouseClick;
inline const uintptr_t& FireMouseHoverEnter = ClientOffsets::FireMouseHoverEnter;
inline const uintptr_t& FireMouseHoverLeave = ClientOffsets::FireMouseHoverLeave;
inline const uintptr_t& FireProximityPrompt = ClientOffsets::FireProximityPrompt;
inline const uintptr_t& TaskSchedulerTargetFps = ClientOffsets::Flags::TaskSchedulerTargetFps;
} 

namespace DataModel
{
inline const uintptr_t& Children = ClientOffsets::DataModel::Children;
inline const uintptr_t& ClassDescriptor = ClientOffsets::Instance::ClassDescriptor;
inline const uintptr_t& FakeDataModelToDataModel = ClientOffsets::DataModel::FakeDataModelToDataModel;
inline const uintptr_t& FakeDataModelPointer = ClientOffsets::DataModel::FakeDataModelPointer;

} 

namespace signal_offsets
{
constexpr uintptr_t signature = ClientOffsets::RemoteEvent::SignatureFromDescriptor;

namespace connection
{
constexpr uintptr_t next = ClientOffsets::Connection::next;
constexpr uintptr_t enabled = ClientOffsets::Connection::enabled;
constexpr uintptr_t slot_wrapper = ClientOffsets::Connection::slot_wrapper;
constexpr uintptr_t slot_wrapper_self = 0x38;
} 

namespace slot_wrapper
{
constexpr uintptr_t thread = ClientOffsets::Slot_wrapper::thread;
constexpr uintptr_t function_id = ClientOffsets::Signal::SignalSlot::Refs::functionRefId;
constexpr uintptr_t weak_object_ref_fallback = 0x90;
constexpr uintptr_t weak_object_ref = ClientOffsets::Slot_wrapper::weak_object_ref;
constexpr uintptr_t weak_object_ref_legacy = 0x68;
} 

namespace getter
{
constexpr uintptr_t chain = 0x68;
constexpr uintptr_t self = 0x18;
constexpr uintptr_t container = 0x50;
constexpr uintptr_t container_thread = 0x28;
} 
} 

namespace Connection
{
inline constexpr uintptr_t enabled = ClientOffsets::Connection::enabled;
inline constexpr uintptr_t next = ClientOffsets::Connection::next;
inline constexpr uintptr_t slot_wrapper = ClientOffsets::Connection::slot_wrapper;
inline constexpr uintptr_t slot_wrapper_self = 0x38;
} 

namespace SlotWrapper
{
inline constexpr uintptr_t function_id = ClientOffsets::Signal::SignalSlot::Refs::functionRefId;
inline constexpr uintptr_t thread = ClientOffsets::Slot_wrapper::thread;
inline constexpr uintptr_t weak_object_ref = ClientOffsets::Slot_wrapper::weak_object_ref;
} 

namespace connection = signal_offsets::connection;
namespace slot_wrapper = signal_offsets::slot_wrapper;

namespace signal_slot
{
inline constexpr uintptr_t is_once = ClientOffsets::Signal::SignalSlot::isOnce;
}
namespace Extras
{
inline const uintptr_t& k_table = ClientOffsets::RobloxProperty::KTable;
}

namespace ExtraSpace
{
inline const uintptr_t& RequireBypass = ClientOffsets::ScriptContext::RequireBypass;
inline const uintptr_t& ScriptContextToResume = ClientOffsets::ScriptContext::Face;
} 

namespace Scripts
{
inline const uintptr_t& LocalScriptByteCode = ClientOffsets::LocalScript::ProtectedString;
inline const uintptr_t& ModuleScriptByteCode = ClientOffsets::ModuleScript::ProtectedString;
} 

namespace InstanceBridge
{
inline const uintptr_t& Push = ClientOffsets::InstanceBridge::Push;
}

namespace ClassDescriptor
{
inline const uintptr_t& GetPropertyData = ClientOffsets::RobloxProperty::InternPropertyName;
inline const uintptr_t& GetProperty = ClientOffsets::RobloxProperty::GetProperty;
} 

namespace RobloxThread
{
inline const uintptr_t& IdentityPtr = ClientOffsets::RobloxThread::IdentityPtr;
inline const uintptr_t& GetTlsPointer = ClientOffsets::RobloxThread::GetTlsPointer;
} 

namespace Scheduler
{
inline const uintptr_t& TaskScheduler = ClientOffsets::RawScheduler; 
inline const uintptr_t& JobStart = ClientOffsets::jobs_offsets::start;
inline const uintptr_t& JobEnd = ClientOffsets::jobs_offsets::end;
inline const uintptr_t& JobTypeName = ClientOffsets::jobs_offsets::job_name;
} 

namespace Render
{
inline const uintptr_t& RenderJobToRenderView = ClientOffsets::RenderView::RenderJobToView;
inline const uintptr_t& RenderViewToRobloxDevice = ClientOffsets::RenderView::ViewToDevice;
inline const uintptr_t& RobloxDeviceToSwapChain = ClientOffsets::RenderView::DeviceToSwapChain;
} 

namespace Capabilities
{
inline const uintptr_t& GetCapabilities = ClientOffsets::RobloxThread::GetCapabilities;
inline const uintptr_t& Capabilities = ClientOffsets::RobloxThread::IdentityStructCapabilities;
} 
namespace Instance
{
inline const uintptr_t& PropertyDescriptorBitFlags = ClientOffsets::Property::Flags;
const uintptr_t Properties = 0x28;
inline const uintptr_t& ScriptableMask = ClientOffsets::Property::FlagScriptable;
inline const uintptr_t& ClassDescriptor = ClientOffsets::Instance::ClassDescriptor;
inline const uintptr_t& ClassName = ClientOffsets::ClassDescriptor::Name;
inline const uintptr_t& Primitive = ClientOffsets::BasePart::Primitive;
inline const uintptr_t& Overlap = ClientOffsets::BasePart::PrimitiveStructure::Overlap;
const uintptr_t Parent = 0x60;
inline const uintptr_t& Children = ClientOffsets::DataModel::Children;
inline constexpr uintptr_t Name = 0x68;
inline constexpr uintptr_t NameString = 0x8;
} 
namespace Raknet
{
inline const uintptr_t& RakPeer = ClientOffsets::RakNet::JobToPeerOff;
inline const uintptr_t& RakPeerVTableSize = ClientOffsets::RakNet::VTableSlotCount * sizeof(uintptr_t);
const uintptr_t idx_Connect = 13;
inline const uintptr_t& idx_Send = ClientOffsets::RakNet::SendSlot;
const uintptr_t idx_Receive = 25;
} 
} 

namespace BytecodeOffset
{
inline constexpr uintptr_t Pointer = ClientOffsets::ProtectedString::Data;
inline constexpr uintptr_t Size = ClientOffsets::ProtectedString::Size;
inline constexpr uintptr_t LocalScriptByteCode = ClientOffsets::LocalScript::ProtectedString;
inline constexpr uintptr_t ModuleScriptByteCode = ClientOffsets::ModuleScript::ProtectedString;

} 

namespace Roblox
{
inline ::sober::port::LazyPtr<uintptr_t> k_table{&Offsets::Extras::k_table};
inline ::sober::port::LazyFn<uintptr_t (*)(int, const char*, ...)> Print{&Offsets::Print};
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*)> Luau_Execute{&Offsets::Luau::Luau_Execute};
inline ::sober::port::LazyFn<lua_State * (__fastcall*)(uint64_t, uint64_t*, uint64_t*)> GetLuaStateForInstance{&Offsets::GetLuaStateForInstance};

struct ScriptContextResumeAdapter
{
    int operator()(uintptr_t scFace, RBX::debugger_result_t* out, RBX::LiveThreadRef** ref, int32_t nresults,
                   bool flag, const std::string*  ) const
    {
        if (!Offsets::ScriptContextResume || !scFace || !ref || !*ref)
            return -1;
        alignas(16) unsigned char result[0x80]{};
        struct
        {
            RBX::LiveThreadRef* ptr;
            void* ctrl; 
        } shared{*ref, nullptr};
        using Fn = void* (*)(void*, uintptr_t, void*, uint32_t, uint8_t, const void*);
        reinterpret_cast<Fn>(Offsets::ScriptContextResume)(result, scFace, &shared, static_cast<uint32_t>(nresults),
                                                           flag ? 1 : 0, nullptr);
        const int32_t status = *reinterpret_cast<const int32_t*>(result);
        if (out)
            out->result = status;
        return status;
    }
};
inline ScriptContextResumeAdapter ScriptContextResume;

inline ::sober::port::LazyFn<LuaVMLoad_t> LuaVMLoad{&Offsets::LuaVMLoad};

namespace Signal
{
inline ::sober::port::LazyFn<void(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, bool, bool)> FireTouchInterest{&Offsets::Signals::FireTouchInterest};
}

namespace InstanceBridge
{
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, std::uintptr_t)> UintPtr{&Offsets::InstanceBridge::Push};
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, std::shared_ptr<std::uintptr_t*>)> SharedInstance{&Offsets::InstanceBridge::Push};
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, void**)> Void{&Offsets::InstanceBridge::Push};
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, void*)> Void2{&Offsets::InstanceBridge::Push};
inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, std::weak_ptr<std::uintptr_t>)> Weak{&Offsets::InstanceBridge::Push};

inline bool PushLibcxxWeakInstance(lua_State* L, const LibcxxWeakPtr& wp)
{
    if (!L || wp.expired() || !Offsets::InstanceBridge::Push)
        return false;
    auto* owners = reinterpret_cast<volatile int64_t*>(wp.ctrl + 8);
    int64_t cur = *owners;
    while (cur >= 0)
    {
        if (__sync_bool_compare_and_swap(owners, cur, cur + 1))
        {
            struct { std::uintptr_t ptr; std::uintptr_t ctrl; } sp{wp.ptr, wp.ctrl};
            using PushRawT = void (*)(lua_State*, const void*);
            reinterpret_cast<PushRawT>(InstanceBridge::UintPtr.addr())(L, &sp);
            if (__sync_fetch_and_add(owners, -1) == 0)
            {
                auto* vtbl = *reinterpret_cast<void***>(wp.ctrl);
                reinterpret_cast<void (*)(std::uintptr_t)>(vtbl[2])(wp.ctrl);
                auto* weakOwners = reinterpret_cast<volatile int64_t*>(wp.ctrl + 16);
                if (*weakOwners == 0 || __sync_fetch_and_add(weakOwners, -1) == 0)
                    reinterpret_cast<void (*)(std::uintptr_t)>(vtbl[4])(wp.ctrl);
            }
            return true;
        }
        cur = *owners;
    }
    return false;
}
} 

using InternT = std::uintptr_t(__fastcall*)(std::uintptr_t, const char*);
using FindBucketT = LookupResult*(__fastcall*)(std::uintptr_t, LookupResult*, const std::uintptr_t*, std::uint32_t);

inline std::uintptr_t InternName(const char* name)
{
    if (!name || !name[0])
        return 0;
    const auto function = reinterpret_cast<InternT>(Offsets::ClassDescriptor::GetPropertyData);
    const std::uintptr_t manager =
        *reinterpret_cast<const std::uintptr_t*>(ClientOffsets::RobloxProperty::NameManagerPtr);
    if (!manager)
        return 0;
    return function(manager, name);
}

inline LookupResult* FindBucket(std::uintptr_t table, LookupResult* output, const std::uintptr_t* key,
                                std::uint32_t mode)
{
    const auto function = reinterpret_cast<FindBucketT>(Offsets::ClassDescriptor::GetProperty);
    return function(table, output, key, mode);
}
using fireclick_t = void(__fastcall*)(void* clickDetector, float distance, void* player);
inline ::sober::port::LazyFn<fireclick_t> FireMouseClick{&Offsets::Flags::FireMouseClick};
inline ::sober::port::LazyFn<fireclick_t> FireRightMouseClick{&Offsets::Flags::FireRightMouseClick};

using firehover_enter_t = void(__fastcall*)(void* clickDetector, void* unused, float distance, void* player);
using firehover_t = void(__fastcall*)(void* clickDetector, void* player);
inline ::sober::port::LazyFn<firehover_enter_t> FireMouseHover{&Offsets::Flags::FireMouseHoverEnter};
inline ::sober::port::LazyFn<firehover_t> FireMouseHoverLeave{&Offsets::Flags::FireMouseHoverLeave};

inline ::sober::port::LazyFn<uintptr_t(__fastcall*)(lua_State*, int, void*, bool, int)> CastArgs{&Offsets::reflections::CastArgs};
inline ::sober::port::LazyFn<__int64(__fastcall*)(int*)> GetCapabilities{&Offsets::Capabilities::GetCapabilities};

using TGetIdentityStruct = void*(__fastcall*)(uintptr_t, uint32_t);
inline uintptr_t GetIdentityStruct(uintptr_t identityData)
{
    if (!identityData)
        return 0;
    return reinterpret_cast<uintptr_t>(
        reinterpret_cast<TGetIdentityStruct>(Offsets::RobloxThread::GetTlsPointer)(identityData, 1));
}

inline ::sober::port::LazyFn<void(__thiscall*)(uintptr_t)> FireProximityPrompt{&Offsets::Flags::FireProximityPrompt};
inline ::sober::port::LazyFn<void(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, bool, bool)> FireTouchInterest{&Offsets::Signals::FireTouchInterest};

inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, void*)> PushInstance{&Offsets::InstanceBridge::Push};
inline ::sober::port::LazyFn<void(__fastcall*)(uintptr_t*)> DisconnectConnection{&Offsets::Signals::DisconnectConnect};

using GetPropertyT = uintptr_t (*)(uintptr_t, uintptr_t*);
using GetPropertyDataT = uintptr_t (*)(uintptr_t, uintptr_t*);

inline ::sober::port::LazyFn<GetPropertyT> GetProperty{&Offsets::ClassDescriptor::GetProperty};
inline ::sober::port::LazyFn<GetPropertyDataT> GetPropertyData{&Offsets::ClassDescriptor::GetPropertyData};

inline ::sober::port::LazyFn<void(__fastcall*)(lua_State*, void*)> Void2{&Offsets::InstanceBridge::Push};

using TaskDeferT = int(__fastcall*)(lua_State*);
inline ::sober::port::LazyFn<TaskDeferT> TaskDefer{&Offsets::TaskDefer};

using LuaD_ThrowT = void(__fastcall*)(lua_State*, int);
inline ::sober::port::LazyFn<LuaD_ThrowT> LuaD_Throw{&Offsets::luaD_throw};

} 
