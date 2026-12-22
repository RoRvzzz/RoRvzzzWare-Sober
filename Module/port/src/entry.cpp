

#include "core/autoexec/autoexec.hpp"
#include "core/communication/communication.hpp"
#include "core/diagnostics/log.hpp"
#include "core/globals.hpp"
#include "core/instances/instance_manager.hpp"
#include "core/module_info.hpp"
#include "core/roblox/offsets/client.hpp"
#include "core/updater/updater.hpp"
#include "handler/tp_handler.hpp"
#include "renderer/graphics.hpp"
#include "renderer/ui/ui.hpp"

#include "port/hook.hpp"
#include "port/paths.hpp"
#include "port/rva_slot.hpp"
#include "port/seh.hpp"

#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>

namespace
{
enum class LuauPatchResult : int
{
    Applied = 0,
    AlreadyApplied,
    NotBound,
    UnexpectedOpcode,
    PatchFailed,
};

std::atomic<bool> g_mainStarted{false};

bool patch_code(void* address, const void* bytes, size_t length)
{
    std::string err;
    if (::sober::port::hook::write_code(address, bytes, length, &err))
        return true;
    LOG_ERROR("Module", "code patch failed: %s", err.c_str());
    return false;
}

LuauPatchResult LuauLoadDtc()
{
    const uintptr_t at = ClientOffsets::Security::LuauLoadDtcPatch;
    if (at == 0 || !::sober::port::roblox_image().contains(at))
        return LuauPatchResult::NotBound;
    auto* target = reinterpret_cast<unsigned char*>(at);
    const uint8_t original = *target;
    if (original == 0xEB)
        return LuauPatchResult::AlreadyApplied;
    if (original < 0x70 || original > 0x7F)
        return LuauPatchResult::UnexpectedOpcode;
    const uint8_t jmp[] = {0xEB};
    return patch_code(target, jmp, sizeof(jmp)) ? LuauPatchResult::Applied : LuauPatchResult::PatchFailed;
}
} 

__attribute__((noinline)) void SehSelfTest()
{
    volatile int recovered = 0;
    SOBER_TRY
    {
        volatile int v = *reinterpret_cast<volatile int*>(static_cast<uintptr_t>(0x10));
        (void)v;
    }
    SOBER_EXCEPT
    {
        recovered = 1;
    }
    LOGF("Module", "SEH self-test: %s (last signal %d)", recovered ? "recovered from fault" : "no fault taken",
         ::sober::port::seh_last_signal());
}

extern "C" void orion_prof_start(); 

static uintptr_t g_identityTlsKeyHolder = 0;
extern "C" void orion_bind_identity_tls(uintptr_t getter, uintptr_t key)
{
    if (!getter || !key)
        return;
    g_identityTlsKeyHolder = key;
    ClientOffsets::RobloxThread::GetTlsPointer = getter;
    ClientOffsets::RobloxThread::IdentityPtr = reinterpret_cast<uintptr_t>(&g_identityTlsKeyHolder);
}

extern "C" __attribute__((visibility("default"))) void orion_port_main()
{
    if (g_mainStarted.exchange(true, std::memory_order_acq_rel))
        return;
    
    if (const char* inert = std::getenv("ORION_INERT"); inert && inert[0] == '1')
        return;

    LogFile::Init();
    LOGF("Module", "RoRvzzz-Ware v1.0.0 [Sober] started; pid=%d", static_cast<int>(getpid()));
    
    
    ::sober::port::seh_install();
    orion_prof_start();
    if (const char* t = std::getenv("ORION_SEH_SELFTEST"); t && t[0] == '1')
        SehSelfTest();

    switch (LuauLoadDtc())
    {
    case LuauPatchResult::Applied:
        LOGF("Module", "LuauLoadDtc patch applied");
        break;
    case LuauPatchResult::AlreadyApplied:
        LOGF("Module", "LuauLoadDtc patch already present");
        break;
    case LuauPatchResult::NotBound:
        LOGF("Module", "LuauLoadDtc skipped: ClientOffsets::Security::LuauLoadDtcPatch not bound for this build");
        break;
    case LuauPatchResult::UnexpectedOpcode:
        LOG_ERROR("Module", "LuauLoadDtc skipped: unexpected opcode at target");
        break;
    case LuauPatchResult::PatchFailed:
        LOG_ERROR("Module", "LuauLoadDtc failed: mprotect/write");
        break;
    }

    
    
    

    
    
    const std::filesystem::path orionRoot = ::sober::port::data_dir();
    Shared::workspace_folder = orionRoot / "Workspace";
    Shared::scripts_folder = orionRoot / "Scripts";
    {
        std::error_code ec;
        std::filesystem::create_directories(Shared::workspace_folder, ec);
        std::filesystem::create_directories(Shared::scripts_folder, ec);
    }
    module::core::graphics::ui::ensure_builtin_scripts();

    AutoExec::Initialize();
    Communication::Initialize();
    Instances::Initialize();
    TpHandler::Initialize();

    module::core::graphics::graphics->initialize();
    module::core::graphics::ui::c_ui::queue_toast("RoRvzzz-Ware", "Welcome to RoRvzzz-Ware v1.0.0 [Sober]");
}
