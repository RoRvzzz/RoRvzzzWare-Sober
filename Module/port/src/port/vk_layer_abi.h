#pragma once

#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>

#define ORION_VK_ABI_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OrionVkDeviceInfo
{
    VkInstance instance;
    VkPhysicalDevice physicalDevice;
    VkDevice device;
    PFN_vkGetInstanceProcAddr nextGetInstanceProcAddr;
    PFN_vkGetDeviceProcAddr nextGetDeviceProcAddr;
    PFN_vkSetDeviceLoaderData setDeviceLoaderData; 
    uint32_t apiVersion;                           
} OrionVkDeviceInfo;

typedef struct OrionVkHooks
{
    uint32_t abi; 
    void (*device_created)(const OrionVkDeviceInfo* info);
    void (*device_destroyed)(VkDevice device); 
    void (*queue_obtained)(VkDevice device, VkQueue queue, uint32_t family, uint32_t index);
    void (*swapchain_created)(VkDevice device, VkSwapchainKHR swapchain, const VkSwapchainCreateInfoKHR* info);
    void (*swapchain_destroyed)(VkDevice device, VkSwapchainKHR swapchain); 
    
    VkResult (*present)(VkQueue queue, const VkPresentInfoKHR* info, PFN_vkQueuePresentKHR next);
} OrionVkHooks;

typedef const OrionVkHooks* (*PFN_orion_vk_hooks)(void);

#ifdef __cplusplus
}
#endif
