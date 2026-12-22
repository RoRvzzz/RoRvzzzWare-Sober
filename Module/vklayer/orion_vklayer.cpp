

#include "port/vk_layer_abi.h"

#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#define LAYER_EXPORT extern "C" __attribute__((visibility("default")))

namespace
{
bool Dbg()
{
    static const bool on = [] { const char* e = std::getenv("ORION_VKLAYER_DEBUG"); return e && e[0] == '1'; }();
    return on;
}
#define LDBG(...)                                                                                                      \
    do                                                                                                                 \
    {                                                                                                                  \
        if (Dbg())                                                                                                     \
        {                                                                                                              \
            std::fprintf(stderr, "[orion-vklayer] " __VA_ARGS__);                                                      \
            std::fputc('\n', stderr);                                                                                  \
            std::fflush(stderr);                                                                                       \
        }                                                                                                              \
    } while (0)

using Key = void*;
inline Key KeyOf(const void* dispatchable)
{
    return *static_cast<void* const*>(dispatchable); 
}

struct InstanceData
{
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkDestroyInstance destroyInstance = nullptr;
    uint32_t apiVersion = 0;
};

struct DeviceData
{
    VkDevice device = VK_NULL_HANDLE;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    PFN_vkDestroyDevice destroyDevice = nullptr;
    PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
    PFN_vkGetDeviceQueue2 getDeviceQueue2 = nullptr;
    PFN_vkCreateSwapchainKHR createSwapchain = nullptr;
    PFN_vkDestroySwapchainKHR destroySwapchain = nullptr;
    PFN_vkQueuePresentKHR queuePresent = nullptr;
    const OrionVkHooks* hooks = nullptr;
};

std::mutex g_mu;
std::unordered_map<Key, InstanceData> g_instances;
std::unordered_map<Key, DeviceData> g_devices;

bool FindInstance(const void* h, InstanceData& out)
{
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_instances.find(KeyOf(h));
    if (it == g_instances.end())
        return false;
    out = it->second;
    return true;
}

bool FindDevice(const void* h, DeviceData& out)
{
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_devices.find(KeyOf(h));
    if (it == g_devices.end())
        return false;
    out = it->second;
    return true;
}

const OrionVkHooks* ResolveHooks()
{
    auto fn = reinterpret_cast<PFN_orion_vk_hooks>(dlsym(RTLD_DEFAULT, "orion_vk_hooks"));
    const OrionVkHooks* h = fn ? fn() : nullptr;
    return h && h->abi == ORION_VK_ABI_VERSION ? h : nullptr;
}

template <typename T>
T* FindChain(const void* pNext, VkStructureType type, VkLayerFunction function)
{
    for (auto* p = static_cast<const VkBaseInStructure*>(pNext); p; p = p->pNext)
        if (p->sType == type && reinterpret_cast<const T*>(p)->function == function)
            return const_cast<T*>(reinterpret_cast<const T*>(p));
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateInstance(const VkInstanceCreateInfo* ci, const VkAllocationCallbacks* a,
                                                    VkInstance* out)
{
    auto* link = FindChain<VkLayerInstanceCreateInfo>(ci->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO,
                                                      VK_LAYER_LINK_INFO);
    if (!link || !link->u.pLayerInfo)
        return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext; 
    auto create = reinterpret_cast<PFN_vkCreateInstance>(gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!create)
        return VK_ERROR_INITIALIZATION_FAILED;
    const VkResult r = create(ci, a, out);
    LDBG("CreateInstance -> %d instance=%p", r, r == VK_SUCCESS ? (void*)*out : nullptr);
    if (r != VK_SUCCESS)
        return r;
    InstanceData d;
    d.instance = *out;
    d.gipa = gipa;
    d.destroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(gipa(*out, "vkDestroyInstance"));
    d.apiVersion = ci->pApplicationInfo ? ci->pApplicationInfo->apiVersion : 0;
    std::lock_guard<std::mutex> lock(g_mu);
    g_instances[KeyOf(*out)] = d;
    return r;
}

VKAPI_ATTR void VKAPI_CALL Layer_DestroyInstance(VkInstance instance, const VkAllocationCallbacks* a)
{
    if (!instance)
        return;
    InstanceData d;
    if (!FindInstance(instance, d))
        return;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_instances.erase(KeyOf(instance));
    }
    if (d.destroyInstance)
        d.destroyInstance(instance, a);
}

VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo* ci,
                                                  const VkAllocationCallbacks* a, VkDevice* out)
{
    auto* link =
        FindChain<VkLayerDeviceCreateInfo>(ci->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO, VK_LAYER_LINK_INFO);
    auto* loaderData = FindChain<VkLayerDeviceCreateInfo>(ci->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO,
                                                          VK_LOADER_DATA_CALLBACK);
    InstanceData inst;
    LDBG("CreateDevice phys=%p link=%p loaderData=%p", (void*)phys, (void*)link, (void*)loaderData);
    if (!link || !link->u.pLayerInfo || !FindInstance(phys, inst))
    {
        LDBG("CreateDevice: no chain link or unknown physical device");
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    PFN_vkGetInstanceProcAddr gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr gdpa = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    auto create = reinterpret_cast<PFN_vkCreateDevice>(gipa(inst.instance, "vkCreateDevice"));
    if (!create)
        return VK_ERROR_INITIALIZATION_FAILED;
    const VkResult r = create(phys, ci, a, out);
    LDBG("CreateDevice -> %d device=%p", r, r == VK_SUCCESS ? (void*)*out : nullptr);
    if (r != VK_SUCCESS)
        return r;

    DeviceData d;
    d.device = *out;
    d.gdpa = gdpa;
#define LOAD(field, name) d.field = reinterpret_cast<decltype(d.field)>(gdpa(*out, name))
    LOAD(destroyDevice, "vkDestroyDevice");
    LOAD(getDeviceQueue, "vkGetDeviceQueue");
    LOAD(getDeviceQueue2, "vkGetDeviceQueue2");
    LOAD(createSwapchain, "vkCreateSwapchainKHR");
    LOAD(destroySwapchain, "vkDestroySwapchainKHR");
    LOAD(queuePresent, "vkQueuePresentKHR");
#undef LOAD
    d.hooks = ResolveHooks();
    LDBG("device hooks=%p present=%p swapchain=%p", (const void*)d.hooks, (void*)d.queuePresent,
         (void*)d.createSwapchain);
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_devices[KeyOf(*out)] = d;
    }
    if (d.hooks && loaderData)
    {
        OrionVkDeviceInfo info{};
        info.instance = inst.instance;
        info.physicalDevice = phys;
        info.device = *out;
        info.nextGetInstanceProcAddr = gipa;
        info.nextGetDeviceProcAddr = gdpa;
        info.setDeviceLoaderData = loaderData->u.pfnSetDeviceLoaderData;
        info.apiVersion = inst.apiVersion;
        d.hooks->device_created(&info);
    }
    return r;
}

VKAPI_ATTR void VKAPI_CALL Layer_DestroyDevice(VkDevice device, const VkAllocationCallbacks* a)
{
    if (!device)
        return;
    DeviceData d;
    if (!FindDevice(device, d))
        return;
    if (d.hooks)
        d.hooks->device_destroyed(device);
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_devices.erase(KeyOf(device));
    }
    if (d.destroyDevice)
        d.destroyDevice(device, a);
}

VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue(VkDevice device, uint32_t family, uint32_t index, VkQueue* q)
{
    DeviceData d;
    if (!FindDevice(device, d))
        return;
    d.getDeviceQueue(device, family, index, q);
    if (d.hooks && q && *q)
        d.hooks->queue_obtained(device, *q, family, index);
}

VKAPI_ATTR void VKAPI_CALL Layer_GetDeviceQueue2(VkDevice device, const VkDeviceQueueInfo2* qi, VkQueue* q)
{
    DeviceData d;
    if (!FindDevice(device, d) || !d.getDeviceQueue2)
        return;
    d.getDeviceQueue2(device, qi, q);
    if (d.hooks && q && *q)
        d.hooks->queue_obtained(device, *q, qi->queueFamilyIndex, qi->queueIndex);
}

VKAPI_ATTR VkResult VKAPI_CALL Layer_CreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* ci,
                                                        const VkAllocationCallbacks* a, VkSwapchainKHR* out)
{
    DeviceData d;
    if (!FindDevice(device, d) || !d.createSwapchain)
        return VK_ERROR_INITIALIZATION_FAILED;
    VkSwapchainCreateInfoKHR mine = *ci;
    mine.imageUsage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT; 
    VkResult r = d.createSwapchain(device, &mine, a, out);
    if (r != VK_SUCCESS && mine.imageUsage != ci->imageUsage)
    {
        r = d.createSwapchain(device, ci, a, out);
        mine = *ci;
    }
    if (r == VK_SUCCESS && d.hooks)
        d.hooks->swapchain_created(device, *out, &mine);
    return r;
}

VKAPI_ATTR void VKAPI_CALL Layer_DestroySwapchainKHR(VkDevice device, VkSwapchainKHR sc, const VkAllocationCallbacks* a)
{
    DeviceData d;
    if (!FindDevice(device, d) || !d.destroySwapchain)
        return;
    if (d.hooks && sc)
        d.hooks->swapchain_destroyed(device, sc);
    d.destroySwapchain(device, sc, a);
}

VKAPI_ATTR VkResult VKAPI_CALL Layer_QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info)
{
    DeviceData d;
    if (!FindDevice(queue, d) || !d.queuePresent)
        return VK_ERROR_DEVICE_LOST;
    if (d.hooks)
        return d.hooks->present(queue, info, d.queuePresent);
    return d.queuePresent(queue, info);
}

PFN_vkVoidFunction DeviceIntercept(const char* name)
{
#define X(fn)                                                                                                          \
    if (!std::strcmp(name, "vk" #fn))                                                                                  \
        return reinterpret_cast<PFN_vkVoidFunction>(&Layer_##fn);
    X(DestroyDevice)
    X(GetDeviceQueue)
    X(GetDeviceQueue2)
    X(CreateSwapchainKHR)
    X(DestroySwapchainKHR)
    X(QueuePresentKHR)
#undef X
    return nullptr;
}
} 

LAYER_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL OrionLayer_GetDeviceProcAddr(VkDevice device, const char* name);

LAYER_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL OrionLayer_GetInstanceProcAddr(VkInstance instance,
                                                                                     const char* name)
{
    if (!name)
        return nullptr;
    if (!std::strcmp(name, "vkGetInstanceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&OrionLayer_GetInstanceProcAddr);
    if (!std::strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&OrionLayer_GetDeviceProcAddr);
    if (!std::strcmp(name, "vkCreateInstance"))
        return reinterpret_cast<PFN_vkVoidFunction>(&Layer_CreateInstance);
    if (!std::strcmp(name, "vkDestroyInstance"))
        return reinterpret_cast<PFN_vkVoidFunction>(&Layer_DestroyInstance);
    if (!std::strcmp(name, "vkCreateDevice"))
        return reinterpret_cast<PFN_vkVoidFunction>(&Layer_CreateDevice);
    if (PFN_vkVoidFunction f = DeviceIntercept(name))
        return f;
    if (!instance)
    {
        LDBG("GIPA(null, %s) -> null", name);
        return nullptr;
    }
    InstanceData d;
    if (!FindInstance(instance, d))
    {
        LDBG("GIPA(%p, %s): unknown instance -> null", (void*)instance, name);
        return nullptr;
    }
    PFN_vkVoidFunction f = d.gipa(instance, name);
    if (!f)
        LDBG("GIPA(%p, %s) -> null from next", (void*)instance, name);
    return f;
}

LAYER_EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL OrionLayer_GetDeviceProcAddr(VkDevice device, const char* name)
{
    if (!name)
        return nullptr;
    if (!std::strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<PFN_vkVoidFunction>(&OrionLayer_GetDeviceProcAddr);
    DeviceData d;
    if (!device || !FindDevice(device, d))
    {
        LDBG("GDPA(%p, %s): unknown device -> null", (void*)device, name);
        return nullptr;
    }
    if (PFN_vkVoidFunction f = DeviceIntercept(name))
    {
        
        return d.gdpa(device, name) ? f : nullptr;
    }
    return d.gdpa(device, name);
}

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL OrionLayer_NegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* v)
{
    if (!v || v->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (v->loaderLayerInterfaceVersion > 2)
        v->loaderLayerInterfaceVersion = 2;
    LDBG("negotiate: loader interface %u", v->loaderLayerInterfaceVersion);
    if (v->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    v->pfnGetInstanceProcAddr = &OrionLayer_GetInstanceProcAddr;
    v->pfnGetDeviceProcAddr = &OrionLayer_GetDeviceProcAddr;
    v->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}

#ifdef ORION_VKLAYER_STANDALONE
LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* v)
{
    return OrionLayer_NegotiateLoaderLayerInterfaceVersion(v);
}
#endif
