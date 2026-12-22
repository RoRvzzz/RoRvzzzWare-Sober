

#pragma once
#include "port/rva_slot.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

struct lua_State;

typedef enum
{
    SUCCESS,
    YIELD,
    ERR
} CoroutineResult;

namespace RBX
{
struct LiveThreadRef
{
    int _Refs;
    char Pad0[0x24];
    lua_State* thread;
    int32_t thread_ref;
    int32_t objectId;
};

struct debugger_result_t
{
    std::int32_t result;
    std::int32_t unk[0x4];
};
} 

namespace ClientOffsets
{
inline uintptr_t Print = SOBER_RVA(Print, "ClientOffsets::Print", 0x1DA7660);
inline uintptr_t RawScheduler = SOBER_RVA(RawScheduler, "ClientOffsets::RawScheduler", 0x939D9E8);
inline uintptr_t OpcodeLookupTable = SOBER_RVA(OpcodeLookupTable, "ClientOffsets::OpcodeLookupTable", 0x77E8950);
const uintptr_t AppdataInfoState = 0x380;
inline uintptr_t AppdataInfo = SOBER_RVA(AppdataInfo, "ClientOffsets::AppdataInfo", 0x151C8C0);
inline uintptr_t SingleSurfaceApp = SOBER_RVA(SingleSurfaceApp, "ClientOffsets::SingleSurfaceApp", 0x876F338);
inline uintptr_t LuaVMLoad = SOBER_RVA(LuaVMLoad, "ClientOffsets::LuaVMLoad", 0x200D1B0);
inline uintptr_t FireMouseClick = SOBER_RVA(FireMouseClick, "ClientOffsets::FireMouseClick", 0x47306E0);
inline uintptr_t FireRightMouseClick = SOBER_RVA(FireRightMouseClick, "ClientOffsets::FireRightMouseClick", 0x4730880);

inline uintptr_t FireMouseHoverEnter = SOBER_RVA(FireMouseHoverEnter, "ClientOffsets::FireMouseHoverEnter", 0x4731C50);
inline uintptr_t FireMouseHoverLeave = SOBER_RVA(FireMouseHoverLeave, "ClientOffsets::FireMouseHoverLeave", 0x4731DF0);

inline uintptr_t FireTouchInterest = SOBER_RVA(FireTouchInterest, "ClientOffsets::FireTouchInterest", 0x155F4B0);
inline uintptr_t FireProximityPrompt = SOBER_RVA(FireProximityPrompt, "ClientOffsets::FireProximityPrompt", 0x3B5BC10);

inline uintptr_t TaskDefer = SOBER_RVA(TaskDefer, "ClientOffsets::TaskDefer", 0x21ABEA0);

inline uintptr_t ScriptContextResume = SOBER_RVA(ScriptContextResume, "ClientOffsets::ScriptContextResume", 0x20EA0B0);
inline uintptr_t GetScriptVMState = SOBER_RVA(GetScriptVMState, "ClientOffsets::GetScriptVMState", 0x2018BE0);
inline uintptr_t CastArgs = SOBER_RVA(CastArgs, "ClientOffsets::CastArgs", 0x1F671B0);

namespace InstanceBridge
{
inline uintptr_t Push = SOBER_RVA(Push, "ClientOffsets::InstanceBridge::Push", 0x1FFD5A0);
}

namespace RobloxProperty
{
inline uintptr_t GetProperty = SOBER_RVA(GetProperty, "ClientOffsets::RobloxProperty::GetProperty", 0x1DEADE0);
inline uintptr_t KTable = SOBER_RVA(KTable, "ClientOffsets::RobloxProperty::KTable", 0x8A62A40);
inline uintptr_t NameManagerPtr = SOBER_RVA(NameManagerPtr, "ClientOffsets::RobloxProperty::NameManagerPtr", 0x8AFB408);
inline uintptr_t InternPropertyName = SOBER_RVA(InternPropertyName, "ClientOffsets::RobloxProperty::InternPropertyName", 0x34F65F0); 
inline uintptr_t LookupPropertyName = SOBER_RVA(LookupPropertyName, "ClientOffsets::RobloxProperty::LookupPropertyName", 0x34F6A00);
inline uintptr_t OperatorDelete = SOBER_RVA(OperatorDelete, "ClientOffsets::RobloxProperty::OperatorDelete", 0x4F935D0);

constexpr uintptr_t PropertyMapOffset = 0x1E0;
constexpr uintptr_t MapCount = 0x0;
constexpr uintptr_t MapIndices = 0x8;
constexpr uintptr_t MapEntries = 0x10;
constexpr uintptr_t NameId = 0x20;
constexpr uint32_t MaxNameId = 0x4000;
} 

namespace MemberKind
{
constexpr uint32_t Property = 0;
constexpr uint32_t Callback = 4;
} 

namespace MemberMap
{
constexpr uintptr_t Capacity = 0x1E4; 
constexpr uintptr_t Mask = 0x1F8;     
} 

namespace CallbackDesc
{
constexpr uintptr_t IsAsync = 0x80;
constexpr uintptr_t InstanceOffset = 0x88;
} 

namespace CallbackChain
{
constexpr uintptr_t HolderObject = 0x0;
constexpr uintptr_t CaptureObject = 0x10;
constexpr uintptr_t CaptureContext = 0x0;
constexpr uintptr_t ContextLiveRef = 0x10;
constexpr uintptr_t FunctionImpl = 0x18;
constexpr uintptr_t LambdaLiveRef = 0x10;
constexpr uintptr_t LiveRefAlive = 0x10;
constexpr uintptr_t LiveRefThread = 0x28;
constexpr uintptr_t LiveRefValueRef = 0x34;
} 

namespace RobloxThread
{
inline uintptr_t IdentityPtr = SOBER_RVA(IdentityPtr, "ClientOffsets::RobloxThread::IdentityPtr", 0x8A92708);
inline uintptr_t GetTlsPointer = SOBER_RVA(GetTlsPointer, "ClientOffsets::RobloxThread::GetTlsPointer", 0x8840);
inline uintptr_t GetCapabilities = SOBER_RVA(GetCapabilities, "ClientOffsets::RobloxThread::GetCapabilities", 0x1DECA70);
constexpr uintptr_t IdentityStructIdentity = 0x0;
constexpr uintptr_t IdentityStructCapabilities = 0x28;
constexpr uintptr_t IdentityStructCapabilityResolver = 0x30;
} 

namespace Flags
{
inline uintptr_t LockViolationInstanceCrash = SOBER_RVA(LockViolationInstanceCrash, "ClientOffsets::Flags::LockViolationInstanceCrash", 0x870BC88);
inline uintptr_t LockViolationScriptCrash = SOBER_RVA(LockViolationScriptCrash, "ClientOffsets::Flags::LockViolationScriptCrash", 0x86BE278);
inline uintptr_t TaskSchedulerTargetFps = SOBER_RVA(TaskSchedulerTargetFps, "ClientOffsets::Flags::TaskSchedulerTargetFps", 0x86DBE98);
} 

namespace Bytecode
{
constexpr unsigned OpcodeWireMultiplier = 227;
}

namespace Luau
{
inline uintptr_t Luau_Execute = SOBER_RVA(Luau_Execute, "ClientOffsets::Luau::Luau_Execute", 0x24F78E0);
inline uintptr_t LuaO_NilObject = SOBER_RVA(LuaO_NilObject, "ClientOffsets::Luau::LuaO_NilObject", 0x6C1B2B8);
inline uintptr_t LuaH_DummyNode = SOBER_RVA(LuaH_DummyNode, "ClientOffsets::Luau::LuaH_DummyNode", 0x6C1B170);
inline uintptr_t LuaC_Step = SOBER_RVA(LuaC_Step, "ClientOffsets::Luau::LuaC_Step", 0x24E1D40);
inline uintptr_t GcStep = SOBER_RVA(GcStep, "ClientOffsets::Luau::GcStep", 0x24E1AD0);
inline uintptr_t Freeobj = SOBER_RVA(Freeobj, "ClientOffsets::Luau::Freeobj", 0x24E03E0);
inline uintptr_t Luau_Load = SOBER_RVA(Luau_Load, "ClientOffsets::Luau::Luau_Load", 0x24E5380);
} 

inline uintptr_t LuaD_throw = SOBER_RVA(LuaD_throw, "ClientOffsets::LuaD_throw", 0x24C7210);
inline uintptr_t luaF_freeproto = SOBER_RVA(luaF_freeproto, "ClientOffsets::luaF_freeproto", 0x25527C0);
inline uintptr_t luaF_newproto = SOBER_RVA(luaF_newproto, "ClientOffsets::luaF_newproto", 0x25518F0);
inline uintptr_t luaL_argerrorL = SOBER_RVA(luaL_argerrorL, "ClientOffsets::luaL_argerrorL", 0x24CFA60);
inline uintptr_t currfuncname = SOBER_RVA(currfuncname, "ClientOffsets::currfuncname", 0x24CF9E0);
inline uintptr_t luaG_runerrorL = SOBER_RVA(luaG_runerrorL, "ClientOffsets::luaG_runerrorL", 0x24E3500);
inline uintptr_t luaO_pushvfstring = SOBER_RVA(luaO_pushvfstring, "ClientOffsets::luaO_pushvfstring", 0x2568B90);
inline uintptr_t luaD_rawrunprotected = SOBER_RVA(luaD_rawrunprotected, "ClientOffsets::luaD_rawrunprotected", 0x24C71E0);
inline uintptr_t luaA_toobject = SOBER_RVA(luaA_toobject, "ClientOffsets::luaA_toobject", 0x24C11E0);
inline uintptr_t lua_pushvfstring = SOBER_RVA(lua_pushvfstring, "ClientOffsets::lua_pushvfstring", 0x24C2610);
inline uintptr_t pseudo2addr = SOBER_RVA(pseudo2addr, "ClientOffsets::pseudo2addr", 0x24C1110);
inline uintptr_t lua_clock = SOBER_RVA(lua_clock, "ClientOffsets::lua_clock", 0x254CB00);

namespace LuaError
{
inline uintptr_t readonlyerror = SOBER_RVA(readonlyerror, "ClientOffsets::LuaError::readonlyerror", 0x24E2A30);
inline uintptr_t methoderror = SOBER_RVA(methoderror, "ClientOffsets::LuaError::methoderror", 0x24E29F0);
inline uintptr_t indexerror = SOBER_RVA(indexerror, "ClientOffsets::LuaError::indexerror", 0x24E28F0);
inline uintptr_t ordererror = SOBER_RVA(ordererror, "ClientOffsets::LuaError::ordererror", 0x24E2870);
inline uintptr_t forerrorL = SOBER_RVA(forerrorL, "ClientOffsets::LuaError::forerrorL", 0x24E2740);
} 

inline uintptr_t newpage = SOBER_RVA(newpage, "ClientOffsets::newpage", 0x254D3B0);
inline uintptr_t newclasspage = SOBER_RVA(newclasspage, "ClientOffsets::newclasspage", 0x254DD10);
inline uintptr_t freeclasspage = SOBER_RVA(freeclasspage, "ClientOffsets::freeclasspage", 0x254D1D0);
inline uintptr_t freeblock = SOBER_RVA(freeblock, "ClientOffsets::freeblock", 0x254CC00);
inline uintptr_t luaM_free = SOBER_RVA(luaM_free, "ClientOffsets::luaM_free", 0x254CCC0);
inline uintptr_t luaM_freegco = SOBER_RVA(luaM_freegco, "ClientOffsets::luaM_freegco", 0x254CD70);
inline uintptr_t luaM_visitgco = SOBER_RVA(luaM_visitgco, "ClientOffsets::luaM_visitgco", 0x254CF60);
inline uintptr_t luaM_toobig = SOBER_RVA(luaM_toobig, "ClientOffsets::luaM_toobig", 0x254CBA0);

namespace Signal
{
namespace SignalSlot
{
constexpr uintptr_t disconnected = 0x20;
constexpr uintptr_t engineDisconnect = 0x20;
constexpr uintptr_t isSubmitTask = 0xB4;
constexpr uintptr_t isOnce = 0xB5;
constexpr uintptr_t onceFired = 0xB6;
namespace Refs
{
constexpr uintptr_t luaThreadRefId = 0x30;
constexpr uintptr_t functionRefId = 0x34;
} 
} 

} 

namespace Slot_wrapper
{
constexpr uintptr_t weak_object_ref = 0x68;
constexpr uintptr_t thread = 0x28;
constexpr uintptr_t weak_object_ref_candidates[] = {0x60, 0x28, 0x38, 0x80, 0x68, 0x88};
} 

namespace Connection
{
constexpr uintptr_t next = 0x10;
constexpr uintptr_t enabled = 0x20;
constexpr uintptr_t slot_wrapper = 0x30;
constexpr uintptr_t slot_scan_first = 0x08;
constexpr uintptr_t slot_scan_last = 0x80;
constexpr uintptr_t userdata_slot_alias = 0x08;
constexpr uintptr_t userdata_slot_alias_bias = 0x08;
constexpr uintptr_t userdata_impl_scan_last = 0x50;
} 

namespace jobs_offsets
{
const uintptr_t start = 0xD0; 
const uintptr_t end = 0xD8;   
const uintptr_t stride = 0x10; 

const uintptr_t scriptContext = 0x1B0;

const uintptr_t job_name = 0x18;

const size_t step_slot = 9;
const size_t vtable_slots = 10;
} 

namespace RunService
{
constexpr uintptr_t RenderStepBindings = 0x110;

namespace BindingTree
{
constexpr uintptr_t left = 0x0;
constexpr uintptr_t parent = 0x8;
constexpr uintptr_t right = 0x10;
constexpr uintptr_t isNil = 0x19;
constexpr uintptr_t priority = 0x20;
constexpr uintptr_t vecFirst = 0x28;
constexpr uintptr_t vecLast = 0x30;
} 

namespace Binding
{
constexpr uintptr_t stride = 0x50;
constexpr uintptr_t name = 0x0;
constexpr uintptr_t nameSize = 0x10;
constexpr uintptr_t nameCaps = 0x18;
constexpr uintptr_t callbackObject = 0x30;
} 

namespace CallbackRef
{
constexpr uintptr_t owner = 0x10;
constexpr uintptr_t thread = 0x28;
constexpr uintptr_t threadRefId = 0x30;
constexpr uintptr_t functionRefId = 0x34;
} 

constexpr uintptr_t MaxNameLength = 0x400;
constexpr int MaxPriorityBuckets = 4096;
constexpr int MaxBindingsPerNode = 4096;
constexpr uint32_t MaxRefId = 0x00FFFFFF;
} 

namespace DataModel
{
const uintptr_t Children = 0x70;

const uintptr_t InstanceSubobject = 0x1F0;

const uintptr_t PlaceId = 0x378;

const uintptr_t FakeDataModelToDataModel = 0;
inline uintptr_t FakeDataModelPointer = SOBER_RVA(FakeDataModelPointer, "ClientOffsets::DataModel::FakeDataModelPointer", 0x940D350);
const uintptr_t InParallelPhase = 0x58D;
} 

namespace ScriptContext
{

const uintptr_t Face = 0x990;

const uintptr_t RequireBypass = 0xB3C;

const uintptr_t DataModel = 0x60;
const uintptr_t ModuleLoader = 0xAA8;
const uintptr_t StartedModules = 0xB30;
const uintptr_t ExtraSpaceLink = 0x18;
} 

namespace StartedModuleSet
{
constexpr uintptr_t Head = 0x0;
constexpr uintptr_t Count = 0x8;
constexpr uintptr_t NodeLeft = 0x0;
constexpr uintptr_t NodeParent = 0x8;
constexpr uintptr_t NodeRight = 0x10;
constexpr uintptr_t NodeIsNil = 0x19;
constexpr uintptr_t NodeWeakPtr = 0x20;
constexpr uintptr_t NodeWeakCtrl = 0x28;
} 

namespace BasePart
{

const uintptr_t Primitive = 0x168;
namespace PrimitiveStructure
{
const uintptr_t Overlap = 0x200; 
}
} 

namespace Instance
{
const uintptr_t ClassDescriptor = 0x18;
const uintptr_t SharedRefControl = 0x10;
const uintptr_t SharedRefUseCount = 0x8;
} 

namespace ClassDescriptor
{
const uintptr_t Name = 0x8;
}

namespace Property
{
const uintptr_t Name = 0x8;
const uintptr_t LockSlot = 0x44;
const uintptr_t TypeInfo = 0x70;

const uintptr_t Flags = 0xA9; 
const uintptr_t GetSet = 0xB0;
const uintptr_t GetSetRef = 0xC0;
const uintptr_t GetSetVftGetter = 0x20; 
const uintptr_t GetSetVftSetter = 0x28; 
const uintptr_t RefDescriptorVftGetValue = 0x100;
const uintptr_t EnumDescriptorVftGetValue = 0x110;
inline uintptr_t ValueGetUnavailable = SOBER_RVA(ValueGetUnavailable, "ClientOffsets::Property::ValueGetUnavailable", 0xCA2C70);
inline uintptr_t ValueSetUnavailable = SOBER_RVA(ValueSetUnavailable, "ClientOffsets::Property::ValueSetUnavailable", 0x7F9950);
inline uintptr_t OptionalCoordinateFrameDtor = SOBER_RVA(OptionalCoordinateFrameDtor, "ClientOffsets::Property::OptionalCoordinateFrameDtor", 0x1DCF490);
inline uintptr_t IdentityCoordinateFrame = SOBER_RVA(IdentityCoordinateFrame, "ClientOffsets::Property::IdentityCoordinateFrame", 0x6BB84D8);
const uintptr_t OptionalCoordinateFrameEngaged = 0x2;
const uintptr_t OptionalCoordinateFrameTagMask = 0x3;
inline uintptr_t NetAssetRefRelease = SOBER_RVA(NetAssetRefRelease, "ClientOffsets::Property::NetAssetRefRelease", 0x1DDF0A0);
const uintptr_t NetAssetRefHandleGuid = 0x10;
const uintptr_t NetAssetRefHandleType = 0x20;
inline uintptr_t NetAssetManagerGet = SOBER_RVA(NetAssetManagerGet, "ClientOffsets::Property::NetAssetManagerGet", 0x1DDF600);
const uintptr_t NetAssetProxyHolder = 0x8;
inline uintptr_t NetAssetProxyVftSolidMesh = SOBER_RVA(NetAssetProxyVftSolidMesh, "ClientOffsets::Property::NetAssetProxyVftSolidMesh", 0x74415A8);
inline uintptr_t SolidMeshSize = SOBER_RVA(SolidMeshSize, "ClientOffsets::Property::SolidMeshSize", 0x3643AD0);
inline uintptr_t SolidMeshWrite = SOBER_RVA(SolidMeshWrite, "ClientOffsets::Property::SolidMeshWrite", 0x3643BB0);
const uintptr_t SharedRepWeakCount = 0xC;
inline uintptr_t PushContent = SOBER_RVA(PushContent, "ClientOffsets::Property::PushContent", 0x1FC6DF0);
const uintptr_t ContentSourcePayload = 0x10;
const uintptr_t FacsControlsVector = 0x20;
inline uintptr_t StringTidy = SOBER_RVA(StringTidy, "ClientOffsets::Property::StringTidy", 0x76FAB0);
inline uintptr_t FloatVectorTidy = SOBER_RVA(FloatVectorTidy, "ClientOffsets::Property::FloatVectorTidy", 0x76E690);
inline uintptr_t SharedCountRelease = SOBER_RVA(SharedCountRelease, "ClientOffsets::Property::SharedCountRelease", 0x751F90);
constexpr uint32_t ContentSourceTypeMax = 4;
constexpr uint32_t FlagScriptable = 0x10;
} 

namespace TypeInfo
{
const uintptr_t Name = 0x8;
const uintptr_t TypeNum = 0x30;
} 

namespace EnumItem
{
const uintptr_t Name = 0x8;
const uintptr_t Value = 0x30;
} 

namespace AssetContentMap
{
const uintptr_t Size = 0x0;
const uintptr_t Capacity = 0x4;
const uintptr_t Control = 0x18;
const uintptr_t Slots = 0x20;
const uintptr_t BucketShift = 0xC;
const uintptr_t HeaderHighWater = 0x4;
const uintptr_t HeaderLeafWordBase = 0x10;
const uintptr_t HeaderBitmap = 0x18;
const uintptr_t SlotStride = 0x50;
const uintptr_t SlotKey = 0x0;
const uintptr_t SlotValue = 0x20;
inline uintptr_t Destroy = SOBER_RVA(Destroy, "ClientOffsets::AssetContentMap::Destroy", 0xCB6040);
} 

namespace RemoteEvent
{
const uintptr_t OwningInstance = 0x18;
const uintptr_t SignatureFromDescriptor = 0x60;
const uintptr_t SignatureEndFromDescriptor = 0x68;
const uintptr_t SignatureTypesStart = 0x8;
const uintptr_t SignatureNameStart = 0x0;
const uintptr_t SignatureTypeStride = 0x70;
const uintptr_t RaiseEventVftSlot = 0x20; 
} 

namespace LocalScript
{
const uintptr_t Actor = 0x60;

const uintptr_t ProtectedString = 0;
} 

namespace ModuleScript
{

const uintptr_t ProtectedString = 0x108;
const uintptr_t VmSlotKey = 0x120;
const uintptr_t VmSlotRecord = 0x128;
const uintptr_t VmSlotMap = 0x150;
const uintptr_t Size = 0x158;
constexpr uintptr_t SlotTagMask = 0x7;
} 

namespace ModuleState
{

constexpr uintptr_t State = 0x0;
constexpr uintptr_t Vm = 0x0;
constexpr uintptr_t ResultRef = 0x18;
constexpr uintptr_t WeakRef = 0x1C;
constexpr uintptr_t Size = 0x28;
constexpr uint8_t Loaded = 3;
} 

namespace ModuleStateMap
{

constexpr uintptr_t ListHead = 0x10;
constexpr uintptr_t Count = 0x18;
constexpr uintptr_t NodeNext = 0x0;
constexpr uintptr_t NodeKey = 0x10;
constexpr uintptr_t NodeRecord = 0x18;
} 

namespace Script
{

inline uintptr_t ResolveMmapProtectedString = SOBER_RVA(ResolveMmapProtectedString, "ClientOffsets::Script::ResolveMmapProtectedString", 0);
} 

namespace ProtectedString
{
const uintptr_t Data = 0x18;
const uintptr_t Size = 0x28;
const uintptr_t Kind = 0x10;
const uintptr_t Holder = 0x20;
const uintptr_t HolderData = 0x10;
const uintptr_t HolderSize = 0x18;
} 

namespace RenderView
{
const uintptr_t RenderJobToView = 0x1E0;
const uintptr_t ViewToDevice = 0x10;
const uintptr_t DeviceToSwapChain = 0x80;
} 

namespace RakNet
{
inline uintptr_t PeerVTable = SOBER_RVA(PeerVTable, "ClientOffsets::RakNet::PeerVTable", 0x75B0990);
const int VTableSlotCount = 128;
const int SendSlot = 25;
const uint32_t JobToPeerOff = 0x1E0;
constexpr const char* JobNameSend = "Net Peer Send";
constexpr const char* JobNameRecv = "Net PacketReceive";
} 

namespace RbxTransport
{
inline uintptr_t ConnVTable = SOBER_RVA(ConnVTable, "ClientOffsets::RbxTransport::ConnVTable", 0x76191C0);
const int VTableSlotCount = 30;

const int SendSlot = 7;
const int SendRawSlot = 6;

inline uintptr_t Send = SOBER_RVA(Send, "ClientOffsets::RbxTransport::Send", 0x45EBC40);
inline uintptr_t SendRaw = SOBER_RVA(SendRaw, "ClientOffsets::RbxTransport::SendRaw", 0x45EB960);

const int ConnShadowSlots = 29;

namespace RakNetConn
{
const uintptr_t VTable = 0;
}

const int PayloadDataSlot = 1;
const uint32_t PayloadLenOff = 0x030;
const uint32_t RawPayloadDataOff = 0x010;
const uint32_t RawPayloadLenOff = 0x030;

namespace Client
{
inline uintptr_t MainVTable = SOBER_RVA(MainVTable, "ClientOffsets::RbxTransport::Client::MainVTable", 0x7670720);
inline uintptr_t InterfaceVTable = SOBER_RVA(InterfaceVTable, "ClientOffsets::RbxTransport::Client::InterfaceVTable", 0x76706C0);
const uint32_t InterfaceVPtrOff = 0x98;
const int InterfaceSlotCount = 11;
const int OnReceiveSlot = 3; 
inline uintptr_t OnReceive = SOBER_RVA(OnReceive, "ClientOffsets::RbxTransport::Client::OnReceive", 0x4D234C0);
const uint32_t OwnerConnOff = 0xF78;
const uint32_t OwnerConnScanLimit = 0x1200;
} 
} 

namespace Signal
{

inline uintptr_t FunctionSlotVftable = SOBER_RVA(FunctionSlotVftable, "ClientOffsets::Signal::FunctionSlotVftable", 0x6CD48B0);
inline uintptr_t FunctionSlotAlternateVftable = SOBER_RVA(FunctionSlotAlternateVftable, "ClientOffsets::Signal::FunctionSlotAlternateVftable", 0x7564EF0);
inline uintptr_t WaitSlotVftable = SOBER_RVA(WaitSlotVftable, "ClientOffsets::Signal::WaitSlotVftable", 0x7564CC0);
} 

namespace SharedString
{
const uintptr_t NodeString = 0x18;
const uintptr_t NodeRefCount = 0x38; 
inline uintptr_t Release = SOBER_RVA(Release, "ClientOffsets::SharedString::Release", 0x830090);
} 

namespace Flags
{
inline uintptr_t Registry = SOBER_RVA(Registry, "ClientOffsets::Flags::Registry", 0x8B03AD8);
inline uintptr_t ValueGetSetIntVftable = SOBER_RVA(ValueGetSetIntVftable, "ClientOffsets::Flags::ValueGetSetIntVftable", 0x7679CC8);
inline uintptr_t ValueGetSetDynamicIntVftable = SOBER_RVA(ValueGetSetDynamicIntVftable, "ClientOffsets::Flags::ValueGetSetDynamicIntVftable", 0x7679DE0);
inline uintptr_t ValueGetSetStringVftable = SOBER_RVA(ValueGetSetStringVftable, "ClientOffsets::Flags::ValueGetSetStringVftable", 0x7679A98);
inline uintptr_t ValueGetSetBoolVftable = SOBER_RVA(ValueGetSetBoolVftable, "ClientOffsets::Flags::ValueGetSetBoolVftable", 0x7679980);
inline uintptr_t ValueGetSetDynamicBoolVftable = SOBER_RVA(ValueGetSetDynamicBoolVftable, "ClientOffsets::Flags::ValueGetSetDynamicBoolVftable", 0x7679868);
inline uintptr_t ValueGetSetChannelVftable = SOBER_RVA(ValueGetSetChannelVftable, "ClientOffsets::Flags::ValueGetSetChannelVftable", 0x7679BB0);
inline uintptr_t UseRbxTransportClient = SOBER_RVA(UseRbxTransportClient, "ClientOffsets::Flags::UseRbxTransportClient", 0x86F2598);
inline uintptr_t RakNetFallbackToRbxTransport = SOBER_RVA(RakNetFallbackToRbxTransport, "ClientOffsets::Flags::RakNetFallbackToRbxTransport", 0x871E808);
namespace Reg
{

constexpr uintptr_t ListHead = 0x10;
constexpr uintptr_t Buckets = 0x0;
constexpr uintptr_t Mask = 0x30;
constexpr uintptr_t NodePrevLink = 0x8;
constexpr uintptr_t NodeNext = 0x0;
constexpr uintptr_t NodeKey = 0x10;
constexpr uintptr_t NodeEntry = 0x28;
constexpr uintptr_t EntryStorage = 0x20;
constexpr uintptr_t EntrySnapshot = 0x28;
constexpr size_t MaxFlags = 65536;
} 
} 

namespace Luau
{
inline uintptr_t NewUserdataTagged = SOBER_RVA(NewUserdataTagged, "ClientOffsets::Luau::NewUserdataTagged", 0x24C5420);
inline uintptr_t Throw = SOBER_RVA(Throw, "ClientOffsets::Luau::Throw", 0x24C7210);
inline uintptr_t CallInternal = SOBER_RVA(CallInternal, "ClientOffsets::Luau::CallInternal", 0x24C36D0);
inline uintptr_t CallYieldable = SOBER_RVA(CallYieldable, "ClientOffsets::Luau::CallYieldable", 0x24C72F0);
inline uintptr_t Execute = SOBER_RVA(Execute, "ClientOffsets::Luau::Execute", 0x2504CA0);
inline uintptr_t ExecuteSingleStep = SOBER_RVA(ExecuteSingleStep, "ClientOffsets::Luau::ExecuteSingleStep", 0x24F8140);
inline uintptr_t GetTypeName = SOBER_RVA(GetTypeName, "ClientOffsets::Luau::GetTypeName", 0x24C1E20);
inline uintptr_t GetObjectTypeName = SOBER_RVA(GetObjectTypeName, "ClientOffsets::Luau::GetObjectTypeName", 0x255C860);
inline uintptr_t GetObjectTypeNameString = SOBER_RVA(GetObjectTypeNameString, "ClientOffsets::Luau::GetObjectTypeNameString", 0x255C6D0);
inline uintptr_t GetLine = SOBER_RVA(GetLine, "ClientOffsets::Luau::GetLine", 0x24E23F0);
inline uintptr_t GetWeakRef = SOBER_RVA(GetWeakRef, "ClientOffsets::Luau::GetWeakRef", 0);
} 

namespace ScriptContext
{

inline uintptr_t GetFacet = SOBER_RVA(GetFacet, "ClientOffsets::ScriptContext::GetFacet", 0);
inline uintptr_t GetActorVmSlot = SOBER_RVA(GetActorVmSlot, "ClientOffsets::ScriptContext::GetActorVmSlot", 0);
} 
inline uintptr_t ConnectionDisconnect = SOBER_RVA(ConnectionDisconnect, "ClientOffsets::ConnectionDisconnect", 0x1FD8140);

namespace Security
{

inline uintptr_t LuauLoadDtcPatch = SOBER_RVA(LuauLoadDtcPatch, "ClientOffsets::Security::LuauLoadDtcPatch", 0x24E5570);
}
inline uintptr_t OpcodeDecodeTable = SOBER_RVA(OpcodeDecodeTable, "ClientOffsets::OpcodeDecodeTable", 0x77EBEC0);
} 

namespace ClientBuild
{
inline constexpr const char* Version = "2.748.0.1527"; 
}
