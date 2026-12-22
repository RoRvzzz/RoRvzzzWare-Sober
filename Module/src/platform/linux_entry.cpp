

#include "offsets/linux_offsets.hpp"
#include "offsets/luau_vm_offsets.hpp"
#include "platform/rbx_module.hpp"
#include "vm/luau_bridge.hpp"

#include "port/hook.hpp"
#include "port/overlay_boot.hpp"
#include "port/rva_slot.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include <pthread.h>
#include <sys/prctl.h>
#include <unistd.h>
#include <cstring>

extern "C" void sober_reexec_guard_arm(); 

namespace
{
std::atomic<bool> g_started{false};

void log(const char* tag, const char* msg)
{
    std::fprintf(stderr, "[Sober][%s] %s\n", tag, msg);
    std::fflush(stderr);
}

void self_tag(char* out, size_t len)
{
    char comm[17] = {};
    prctl(PR_GET_NAME, comm, 0, 0, 0);
    std::snprintf(out, len, "pid=%d ppid=%d comm=%s", static_cast<int>(getpid()), static_cast<int>(getppid()), comm);
}

sober::platform::ModuleRegion await_roblox_module()
{
    using namespace std::chrono_literals;
    for (int i = 0; i < 300; ++i) 
    {
        auto region = sober::platform::find_roblox_module();
        if (region.valid())
            return region;
        std::this_thread::sleep_for(100ms);
    }
    return {};
}

bool StageIs(const char* want)
{
    const char* v = std::getenv("ORION_STAGE");
    return v && std::strcmp(v, want) == 0;
}

void Park(const char* where)
{
    char b[128];
    std::snprintf(b, sizeof(b), "ORION_STAGE: worker parked at %s", where);
    log("Module", b);
    for (;;)
        pause();
}

extern "C" void orion_port_main();
extern "C" void orion_bind_identity_tls(uintptr_t getter, uintptr_t key);

using LoadVulkanApiFn = int64_t (*)();
using LoadVulkanInstanceFnsFn = int64_t (*)(uintptr_t instance);
using LoadVulkanDeviceFnsFn = int64_t (*)(uintptr_t device);
LoadVulkanApiFn g_origLoadVulkanApi = nullptr;
LoadVulkanInstanceFnsFn g_origLoadVulkanInstanceFns = nullptr;
LoadVulkanDeviceFnsFn g_origLoadVulkanDeviceFns = nullptr;
uintptr_t g_rbxBase = 0;

struct CachedVulkanEntrypoints
{
    void* gipa = nullptr;
    void* createInstance = nullptr;
    void* enumInstExts = nullptr;
    void* enumInstLayers = nullptr;
    void* enumInstVersion = nullptr;
    bool hasInstanceTable = false;
    uint8_t instanceTable[0x746D670 - 0x746C3F8]{};
    bool hasDeviceTable = false;
    uint8_t deviceTable[0x746D670 - 0x746C400]{};
};
CachedVulkanEntrypoints g_cachedVulkan;

int64_t Hook_LoadVulkanApi()
{
    const int64_t ret = g_origLoadVulkanApi ? g_origLoadVulkanApi() : -3;
    const uintptr_t base = g_rbxBase;
    auto& gipa = *reinterpret_cast<void**>(base + 0x746C3E0);
    auto& createInst = *reinterpret_cast<void**>(base + 0x746C3F0);
    auto& enumExts = *reinterpret_cast<void**>(base + 0x746C6F8);
    auto& enumLayers = *reinterpret_cast<void**>(base + 0x746C700);
    auto& enumVer = *reinterpret_cast<void**>(base + 0x746C3E8);

    if (ret == 0 && createInst != nullptr)
    {
        g_cachedVulkan.gipa = gipa;
        g_cachedVulkan.createInstance = createInst;
        g_cachedVulkan.enumInstExts = enumExts;
        g_cachedVulkan.enumInstLayers = enumLayers;
        g_cachedVulkan.enumInstVersion = enumVer;
        return 0;
    }

    if (g_cachedVulkan.createInstance != nullptr)
    {
        std::fprintf(stderr,
                     "[Sober][Vulkan] sub_23DB067 returned ret=%lld gipa=%p createInst=%p (cached gipa=%p createInst=%p); restoring\n",
                     static_cast<long long>(ret), gipa, createInst, g_cachedVulkan.gipa, g_cachedVulkan.createInstance);
        std::fflush(stderr);
        gipa = g_cachedVulkan.gipa;
        createInst = g_cachedVulkan.createInstance;
        enumExts = g_cachedVulkan.enumInstExts;
        enumLayers = g_cachedVulkan.enumInstLayers;
        enumVer = g_cachedVulkan.enumInstVersion;
        return 0;
    }

    std::fprintf(stderr, "[Sober][Vulkan] sub_23DB067 failed on first call: ret=%lld gipa=%p createInst=%p\n",
                 static_cast<long long>(ret), gipa, createInst);
    std::fflush(stderr);
    return ret;
}

int64_t Hook_LoadVulkanInstanceFns(uintptr_t instance)
{
    const int64_t ret = g_origLoadVulkanInstanceFns ? g_origLoadVulkanInstanceFns(instance) : 0;
    const uintptr_t base = g_rbxBase;
    auto* table = reinterpret_cast<uint8_t*>(base + 0x746C3F8);
    auto* enumPhys = *reinterpret_cast<void**>(base + 0x746C708);
    auto* createDev = *reinterpret_cast<void**>(base + 0x746C5C8);

    if (enumPhys != nullptr && createDev != nullptr)
    {
        std::memcpy(g_cachedVulkan.instanceTable, table, sizeof(g_cachedVulkan.instanceTable));
        g_cachedVulkan.hasInstanceTable = true;
        return ret;
    }

    if (g_cachedVulkan.hasInstanceTable)
    {
        std::fprintf(stderr,
                     "[Sober][Vulkan] sub_23DBBA7(0x%lx) left enumPhys=%p createDev=%p; restoring cached instance table\n",
                     static_cast<unsigned long>(instance), enumPhys, createDev);
        std::fflush(stderr);
        std::memcpy(table, g_cachedVulkan.instanceTable, sizeof(g_cachedVulkan.instanceTable));
        *reinterpret_cast<uintptr_t*>(base + 0x746C3F8) = instance;
    }
    return ret;
}

int64_t Hook_LoadVulkanDeviceFns(uintptr_t device)
{
    const int64_t ret = g_origLoadVulkanDeviceFns ? g_origLoadVulkanDeviceFns(device) : 0;
    const uintptr_t base = g_rbxBase;
    auto* table = reinterpret_cast<uint8_t*>(base + 0x746C400);
    auto* allocCmd = *reinterpret_cast<void**>(base + 0x746C408);
    auto* createImg = *reinterpret_cast<void**>(base + 0x746C5F0);

    if (allocCmd != nullptr && createImg != nullptr)
    {
        std::memcpy(g_cachedVulkan.deviceTable, table, sizeof(g_cachedVulkan.deviceTable));
        g_cachedVulkan.hasDeviceTable = true;
        return ret;
    }

    if (g_cachedVulkan.hasDeviceTable)
    {
        std::fprintf(stderr,
                     "[Sober][Vulkan] sub_23DFDA9(0x%lx) left allocCmd=%p createImg=%p; restoring cached device table\n",
                     static_cast<unsigned long>(device), allocCmd, createImg);
        std::fflush(stderr);
        std::memcpy(table, g_cachedVulkan.deviceTable, sizeof(g_cachedVulkan.deviceTable));
        *reinterpret_cast<uintptr_t*>(base + 0x746C400) = device;
    }
    return ret;
}

struct OrionOffsetsCheck
{
    size_t nonzero, inside, outside;
    const char* firstOutside;
};
extern "C" OrionOffsetsCheck orion_offsets_check(uintptr_t base, uintptr_t end);

void main_thread()
{
    char tag[96];
    self_tag(tag, sizeof(tag));
    char buf[320];
    std::snprintf(buf, sizeof(buf), "worker started in %s", tag);
    log("Module", buf);
    if (StageIs("wstart"))
        Park("wstart");

    const auto roblox = await_roblox_module();
    self_tag(tag, sizeof(tag)); 
    if (!roblox.valid())
    {
        sober::platform::debug_dump_elves();
        std::snprintf(buf, sizeof(buf), "libroblox.so not found in %s; worker parked", tag);
        log("Module", buf);
        
        
        
        
        for (;;)
            pause();
    }

    std::snprintf(buf, sizeof(buf), "libroblox.so base=0x%lx size=0x%lx text=0x%lx+0x%lx build-id=%s map='%s' in %s",
                  static_cast<unsigned long>(roblox.base), static_cast<unsigned long>(roblox.size),
                  static_cast<unsigned long>(roblox.text), static_cast<unsigned long>(roblox.text_size),
                  roblox.build_id.empty() ? "?" : roblox.build_id.c_str(), roblox.path.c_str(), tag);
    log("Module", buf);
    if (StageIs("w0"))
        Park("w0");

    
    if (roblox.build_id != sober::offsets::build::GnuBuildId)
    {
        std::snprintf(buf, sizeof(buf), "build-id mismatch: offsets are for %s; build-specific offsets disabled",
                      sober::offsets::build::GnuBuildId);
        log("Module", buf);
        return;
    }

    g_rbxBase = roblox.base;
    {
        std::string herr;
        void* orig = nullptr;
        if (!sober::port::hook::install(reinterpret_cast<void*>(roblox.base + 0x23DB067),
                                        reinterpret_cast<void*>(&Hook_LoadVulkanApi), &orig, &herr))
        {
            log("Vulkan", ("hook sub_23DB067 failed: " + herr).c_str());
        }
        else
        {
            g_origLoadVulkanApi = reinterpret_cast<LoadVulkanApiFn>(orig);
        }
        void* origInst = nullptr;
        if (!sober::port::hook::install(reinterpret_cast<void*>(roblox.base + 0x23DBBA7),
                                        reinterpret_cast<void*>(&Hook_LoadVulkanInstanceFns), &origInst, &herr))
        {
            log("Vulkan", ("hook sub_23DBBA7 failed: " + herr).c_str());
        }
        else
        {
            g_origLoadVulkanInstanceFns = reinterpret_cast<LoadVulkanInstanceFnsFn>(origInst);
        }
        void* origDev = nullptr;
        if (!sober::port::hook::install(reinterpret_cast<void*>(roblox.base + 0x23DFDA9),
                                        reinterpret_cast<void*>(&Hook_LoadVulkanDeviceFns), &origDev, &herr))
        {
            log("Vulkan", ("hook sub_23DFDA9 failed: " + herr).c_str());
        }
        else
        {
            g_origLoadVulkanDeviceFns = reinterpret_cast<LoadVulkanDeviceFnsFn>(origDev);
        }
    }

    
    
    if (const char* off = std::getenv("ORION_NO_PORT"); !(off && off[0] == '1'))
    {
        const auto rep = ::sober::port::bind_rvas(roblox.base, roblox.base + roblox.size);
        std::snprintf(buf, sizeof(buf), "rva slots: %zu/%zu bound from android_rvas.hpp", rep.bound, rep.total);
        log("Module", buf);
        
        
        
        const auto check = orion_offsets_check(roblox.base, roblox.base + roblox.size);
        std::snprintf(buf, sizeof(buf), "offset check: %zu non-zero, %zu inside libroblox, %zu outside%s%s", check.nonzero,
                      check.inside, check.outside, check.outside ? "; first outside: " : "",
                      check.outside ? check.firstOutside : "");
        log("Module", buf);
        orion_bind_identity_tls(sober::platform::rebase(roblox, sober::offsets::luau_vm::IdentityTlsGet),
                                sober::platform::rebase(roblox, sober::offsets::luau_vm::IdentityTlsKey));
        if (StageIs("w1"))
            Park("w1");
        if (check.outside == 0)
            std::thread(orion_port_main).detach();
        else
            log("Module", "Orion NOT started: offsets point outside libroblox (not rebased). The overlay and input "
                          "backends stay up; fix the offsets binding and relaunch.");
    }

    
    
    
    namespace off = sober::offsets::verified;
    using sober::platform::read_self;
    using sober::platform::rebase;
    const uintptr_t vt = rebase(roblox, off::WaitingHybridScriptsJobVtable);
    const uintptr_t want_slot = rebase(roblox, off::WhsjStepFn);
    const uintptr_t want_ti = rebase(roblox, off::WaitingHybridScriptsJobTypeinfo);
    uintptr_t slot = 0, ti = 0, top = 1;
    const bool rd = vt > roblox.base && vt + (off::WhsjStepSlot + 1) * sizeof(uintptr_t) <= roblox.base + roblox.size &&
                    read_self(vt + off::WhsjStepSlot * sizeof(uintptr_t), &slot, sizeof(slot)) &&
                    read_self(vt - sizeof(uintptr_t), &ti, sizeof(ti)) &&
                    read_self(vt - 2 * sizeof(uintptr_t), &top, sizeof(top));
    const bool whsj_ok = rd && slot == want_slot && ti == want_ti && top == 0;
    std::snprintf(buf, sizeof(buf),
                  "WHSJ vtable @0x%lx: slot%lu=0x%lx (want 0x%lx) typeinfo=0x%lx (want 0x%lx) offset_to_top=%ld -> %s",
                  static_cast<unsigned long>(vt), static_cast<unsigned long>(off::WhsjStepSlot),
                  static_cast<unsigned long>(slot), static_cast<unsigned long>(want_slot), static_cast<unsigned long>(ti),
                  static_cast<unsigned long>(want_ti), static_cast<long>(top), whsj_ok ? "OK" : "MISMATCH");
    log("Module", buf);
    if (!whsj_ok)
    {
        log("Module", "WHSJ anchor does not match this build; stopping");
        return;
    }

    
    {
        std::string why;
        if (!sober::vm::bind(roblox, why))
        {
            log("Module", ("luau bridge: bind FAILED: " + why).c_str());
        }
        else
        {
            const bool ok = sober::vm::verify_roundtrip("local t = {} for i = 1, 3 do t[i] = i * 2 end print(#t)", why);
            log("Module", (std::string("luau bridge: ") + (ok ? "OK, " : "self-test FAILED: ") + why).c_str());
        }
    }

    if (StageIs("w2"))
        Park("w2");

    
    
    
    namespace lay = off::layout;
    uintptr_t sched = 0;
    for (int i = 0; i < 100 && sched == 0; ++i)
    {
        if (!read_self(rebase(roblox, off::RawScheduler), &sched, sizeof(sched)))
            sched = 0;
        if (sched == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (sched < 0x10000 || (sched & 7) != 0)
    {
        std::snprintf(buf, sizeof(buf), "RawScheduler: *0x%lx = 0x%lx (null/implausible); stopping",
                      static_cast<unsigned long>(rebase(roblox, off::RawScheduler)), static_cast<unsigned long>(sched));
        log("Module", buf);
        return;
    }
    
    
    for (int attempt = 0; attempt < 40; ++attempt)
    {
        if (attempt)
            std::this_thread::sleep_for(std::chrono::seconds(1));
        uintptr_t jb = 0, je = 0;
        const bool jobs_rd = read_self(sched + lay::TaskScheduler_JobsBegin, &jb, sizeof(jb)) &&
                             read_self(sched + lay::TaskScheduler_JobsEnd, &je, sizeof(je));
        const size_t njobs = (jobs_rd && je >= jb) ? (je - jb) / lay::TaskScheduler_JobStride : 0;
        const bool jobs_ok = jobs_rd && je >= jb && (je - jb) % lay::TaskScheduler_JobStride == 0 && njobs <= 4096;
        std::snprintf(buf, sizeof(buf), "RawScheduler -> TaskScheduler* 0x%lx, jobs [0x%lx, 0x%lx) count=%zu %s",
                      static_cast<unsigned long>(sched), static_cast<unsigned long>(jb), static_cast<unsigned long>(je), njobs,
                      jobs_ok ? "" : "(implausible)");
        log("Module", buf);
        if (!jobs_ok)
            continue;

        const uintptr_t want_dm_vt = rebase(roblox, off::DataModelVtable);
        size_t in_image = 0, whsj_count = 0, dm_ok = 0;
        for (size_t i = 0; i < njobs; ++i)
        {
            uintptr_t job = 0, jvt = 0;
            if (!read_self(jb + i * lay::TaskScheduler_JobStride, &job, sizeof(job)) || job == 0 ||
                !read_self(job, &jvt, sizeof(jvt)))
                continue;
            if (jvt >= roblox.base && jvt < roblox.base + roblox.size)
                ++in_image;
            if (jvt != vt)
                continue;
            ++whsj_count;
            uintptr_t dm = 0, dmvt = 0;
            const bool dm_rd = read_self(job + lay::DataModelJob_DataModel, &dm, sizeof(dm)) && dm != 0 &&
                               read_self(dm, &dmvt, sizeof(dmvt));
            const bool ok = dm_rd && dmvt == want_dm_vt;
            dm_ok += ok ? 1 : 0;
            std::snprintf(buf, sizeof(buf), "  WHSJ job[%zu]=0x%lx DataModel*=0x%lx vtable=0x%lx (want 0x%lx) -> %s", i,
                          static_cast<unsigned long>(job), static_cast<unsigned long>(dm), static_cast<unsigned long>(dmvt),
                          static_cast<unsigned long>(want_dm_vt), ok ? "OK" : "MISMATCH");
            log("Module", buf);
        }
        std::snprintf(buf, sizeof(buf), "jobs walked: %zu, vtable inside libroblox: %zu, WHSJ: %zu, DataModel vtable OK: %zu",
                      njobs, in_image, whsj_count, dm_ok);
        log("Module", buf);

        if (whsj_count > 0)
            break;
    }

    log("Module", "foundation up; execution pipeline pending offset derivation");
}

void start_once()
{
    if (g_started.exchange(true))
        return;
    std::thread(main_thread).detach();
}

void on_fork_child()
{
    const char* v = std::getenv("ORION_FORK_WORKER");
    if (!(v && v[0] == '1'))
        return;
    g_started.store(false);
    start_once();
}
} 

__attribute__((constructor)) static void sober_module_init()
{
    sober_reexec_guard_arm(); 
    
    if (const char* bare = std::getenv("ORION_BARE"); bare && bare[0] == '1')
    {
        log("Module", "ORION_BARE=1: constructor stops after the re-exec guard");
        return;
    }
    log("Module", "constructor reached; arming worker");
    {
        
        const auto boot = ::sober::port::boot_platform_backends();
        char buf[512];
        std::snprintf(buf, sizeof(buf), "vk layer: %s%s | wayland input: %s%s", boot.layer ? "installed" : "FAILED ",
                      boot.layerError.c_str(), boot.input ? "armed" : "FAILED ", boot.inputError.c_str());
        log("Module", buf);
    }
    if (StageIs("ctor"))
    {
        log("Module", "ORION_STAGE=ctor: no fork hook, no worker");
        return;
    }
    pthread_atfork(nullptr, nullptr, on_fork_child);
    start_once();
}
