#include <dlfcn.h>
#include <link.h>
#include "port/vk_overlay.hpp"

#include "port/vk_layer_abi.h"
#include "port/vk_overlay_spirv.hpp"

#include <imgui.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifndef SOBER_VK_OVERLAY_NO_PATHS
#include "port/paths.hpp"
#endif

namespace sober::port::vk_overlay
{
namespace
{
#define ORION_DEVICE_FNS(X)                                                                                            \
    X(DeviceWaitIdle)                                                                                                  \
    X(CreateCommandPool)                                                                                               \
    X(DestroyCommandPool)                                                                                              \
    X(ResetCommandPool)                                                                                                \
    X(AllocateCommandBuffers)                                                                                          \
    X(BeginCommandBuffer)                                                                                              \
    X(EndCommandBuffer)                                                                                                \
    X(QueueSubmit)                                                                                                     \
    X(CreateFence)                                                                                                     \
    X(DestroyFence)                                                                                                    \
    X(WaitForFences)                                                                                                   \
    X(ResetFences)                                                                                                     \
    X(CreateSemaphore)                                                                                                 \
    X(DestroySemaphore)                                                                                                \
    X(GetSwapchainImagesKHR)                                                                                           \
    X(CreateImageView)                                                                                                 \
    X(DestroyImageView)                                                                                                \
    X(CreateRenderPass)                                                                                                \
    X(DestroyRenderPass)                                                                                               \
    X(CreateFramebuffer)                                                                                               \
    X(DestroyFramebuffer)                                                                                              \
    X(CreateShaderModule)                                                                                              \
    X(DestroyShaderModule)                                                                                             \
    X(CreatePipelineLayout)                                                                                            \
    X(DestroyPipelineLayout)                                                                                           \
    X(CreateGraphicsPipelines)                                                                                         \
    X(DestroyPipeline)                                                                                                 \
    X(CreateDescriptorSetLayout)                                                                                       \
    X(DestroyDescriptorSetLayout)                                                                                      \
    X(CreateDescriptorPool)                                                                                            \
    X(DestroyDescriptorPool)                                                                                           \
    X(AllocateDescriptorSets)                                                                                          \
    X(FreeDescriptorSets)                                                                                              \
    X(UpdateDescriptorSets)                                                                                            \
    X(CreateSampler)                                                                                                   \
    X(DestroySampler)                                                                                                  \
    X(CreateBuffer)                                                                                                    \
    X(DestroyBuffer)                                                                                                   \
    X(GetBufferMemoryRequirements)                                                                                     \
    X(BindBufferMemory)                                                                                                \
    X(CreateImage)                                                                                                     \
    X(DestroyImage)                                                                                                    \
    X(GetImageMemoryRequirements)                                                                                      \
    X(BindImageMemory)                                                                                                 \
    X(AllocateMemory)                                                                                                  \
    X(FreeMemory)                                                                                                      \
    X(MapMemory)                                                                                                       \
    X(UnmapMemory)                                                                                                     \
    X(CmdBeginRenderPass)                                                                                              \
    X(CmdEndRenderPass)                                                                                                \
    X(CmdBindPipeline)                                                                                                 \
    X(CmdBindDescriptorSets)                                                                                           \
    X(CmdBindVertexBuffers)                                                                                            \
    X(CmdBindIndexBuffer)                                                                                              \
    X(CmdSetViewport)                                                                                                  \
    X(CmdSetScissor)                                                                                                   \
    X(CmdPushConstants)                                                                                                \
    X(CmdDrawIndexed)                                                                                                  \
    X(CmdPipelineBarrier)                                                                                              \
    X(CmdCopyBufferToImage)

struct Fns
{
#define DECL(n) PFN_vk##n n = nullptr;
    ORION_DEVICE_FNS(DECL)
#undef DECL
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties = nullptr;
};

struct Buffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};

struct Device;

struct Texture
{
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> pixels; 
    Device* owner = nullptr;     
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    bool ready = false; 
    bool released = false;
    uint64_t releasedAt = 0;
};

struct Frame
{
    VkCommandPool pool = VK_NULL_HANDLE;
    uint32_t poolFamily = UINT32_MAX;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore done = VK_NULL_HANDLE;
    Buffer vtx, idx;
    std::vector<Buffer> staging; 
    bool submitted = false;
};

struct Swapchain
{
    VkSwapchainKHR handle = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    bool srgb = false;
    bool built = false;
    bool broken = false;
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    std::vector<VkFramebuffer> framebuffers;
    std::vector<Frame> frames;
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

struct Device
{
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice handle = VK_NULL_HANDLE;
    PFN_vkSetDeviceLoaderData setLoaderData = nullptr;
    Fns f;
    VkPhysicalDeviceMemoryProperties mem{};
    std::vector<VkQueueFamilyProperties> families;
    std::unordered_map<VkQueue, uint32_t> queues;
    std::unordered_map<VkSwapchainKHR, Swapchain*> swapchains;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE;
    bool baseBuilt = false;
};

std::recursive_mutex g_mu;                      
std::unordered_map<VkDevice, Device*> g_devices; 
std::unordered_map<VkQueue, Device*> g_queueOwner;

std::mutex g_texMu; 
std::vector<Texture*> g_textures;

std::atomic<FrameCallback> g_callback{nullptr};
std::atomic<uint64_t> g_presents{0}, g_drawn{0}, g_passthrough{0};
std::atomic<uint32_t> g_w{0}, g_h{0};
std::atomic<bool> g_fontsDirty{true};
void* g_fontTex = nullptr;

std::mutex g_errMu;
std::string g_lastError;

void SetError(const std::string& e)
{
    std::lock_guard<std::mutex> lock(g_errMu);
    g_lastError = e;
}

constexpr uint64_t kReleaseDelay = 10; 

bool IsSrgb(VkFormat f)
{
    switch (f)
    {
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
    case VK_FORMAT_R8G8B8_SRGB:
    case VK_FORMAT_B8G8R8_SRGB:
    case VK_FORMAT_R16G16B16A16_SFLOAT: 
        return true;
    default:
        return false;
    }
}

uint32_t FindMemory(const Device& d, uint32_t bits, VkMemoryPropertyFlags want)
{
    for (uint32_t i = 0; i < d.mem.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (d.mem.memoryTypes[i].propertyFlags & want) == want)
            return i;
    return UINT32_MAX;
}

void DestroyBuffer(Device& d, Buffer& b)
{
    if (b.mapped)
        d.f.UnmapMemory(d.handle, b.memory);
    if (b.buffer)
        d.f.DestroyBuffer(d.handle, b.buffer, nullptr);
    if (b.memory)
        d.f.FreeMemory(d.handle, b.memory, nullptr);
    b = Buffer{};
}

bool CreateBuffer(Device& d, VkDeviceSize size, VkBufferUsageFlags usage, Buffer& out)
{
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (d.f.CreateBuffer(d.handle, &bi, nullptr, &out.buffer) != VK_SUCCESS)
        return false;
    VkMemoryRequirements req{};
    d.f.GetBufferMemoryRequirements(d.handle, out.buffer, &req);
    const uint32_t type =
        FindMemory(d, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    if (type == UINT32_MAX || d.f.AllocateMemory(d.handle, &ai, nullptr, &out.memory) != VK_SUCCESS ||
        d.f.BindBufferMemory(d.handle, out.buffer, out.memory, 0) != VK_SUCCESS ||
        d.f.MapMemory(d.handle, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped) != VK_SUCCESS)
    {
        DestroyBuffer(d, out);
        return false;
    }
    out.size = size;
    return true;
}

bool BuildBase(Device& d)
{
    if (d.baseBuilt)
        return true;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.minLod = -1000;
    si.maxLod = 1000;
    si.maxAnisotropy = 1.0f;
    VkDescriptorSetLayoutBinding b{};
    b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    b.descriptorCount = 1;
    b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1;
    li.pBindings = &b;
    VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 4};
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2048};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pi.maxSets = 2048;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &ps;
    VkShaderModuleCreateInfo vs{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    vs.codeSize = sizeof(kImguiVertSpv);
    vs.pCode = kImguiVertSpv;
    VkShaderModuleCreateInfo fs{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    fs.codeSize = sizeof(kImguiFragSpv);
    fs.pCode = kImguiFragSpv;

    if (d.f.CreateSampler(d.handle, &si, nullptr, &d.sampler) != VK_SUCCESS ||
        d.f.CreateDescriptorSetLayout(d.handle, &li, nullptr, &d.setLayout) != VK_SUCCESS)
        return false;
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &d.setLayout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pc;
    if (d.f.CreatePipelineLayout(d.handle, &pli, nullptr, &d.pipeLayout) != VK_SUCCESS ||
        d.f.CreateDescriptorPool(d.handle, &pi, nullptr, &d.pool) != VK_SUCCESS ||
        d.f.CreateShaderModule(d.handle, &vs, nullptr, &d.vert) != VK_SUCCESS ||
        d.f.CreateShaderModule(d.handle, &fs, nullptr, &d.frag) != VK_SUCCESS)
        return false;
    d.baseBuilt = true;
    return true;
}

void FreeTextureGpu(Device& d, Texture& t)
{
    if (t.set && d.pool)
        d.f.FreeDescriptorSets(d.handle, d.pool, 1, &t.set);
    if (t.view)
        d.f.DestroyImageView(d.handle, t.view, nullptr);
    if (t.image)
        d.f.DestroyImage(d.handle, t.image, nullptr);
    if (t.memory)
        d.f.FreeMemory(d.handle, t.memory, nullptr);
    t.set = VK_NULL_HANDLE;
    t.view = VK_NULL_HANDLE;
    t.image = VK_NULL_HANDLE;
    t.memory = VK_NULL_HANDLE;
    t.ready = false;
    t.owner = nullptr;
}

void DestroySwapchainObjects(Device& d, Swapchain& s)
{
    std::vector<VkFence> fences;
    for (auto& fr : s.frames)
        if (fr.fence && fr.submitted)
            fences.push_back(fr.fence);
    if (!fences.empty())
        d.f.WaitForFences(d.handle, static_cast<uint32_t>(fences.size()), fences.data(), VK_TRUE, 2000000000ull);
    for (auto& fr : s.frames)
    {
        for (auto& b : fr.staging)
            DestroyBuffer(d, b);
        DestroyBuffer(d, fr.vtx);
        DestroyBuffer(d, fr.idx);
        if (fr.pool)
            d.f.DestroyCommandPool(d.handle, fr.pool, nullptr);
        if (fr.fence)
            d.f.DestroyFence(d.handle, fr.fence, nullptr);
        if (fr.done)
            d.f.DestroySemaphore(d.handle, fr.done, nullptr);
    }
    s.frames.clear();
    for (auto fb : s.framebuffers)
        if (fb)
            d.f.DestroyFramebuffer(d.handle, fb, nullptr);
    for (auto v : s.views)
        if (v)
            d.f.DestroyImageView(d.handle, v, nullptr);
    s.framebuffers.clear();
    s.views.clear();
    if (s.pipeline)
        d.f.DestroyPipeline(d.handle, s.pipeline, nullptr);
    if (s.renderPass)
        d.f.DestroyRenderPass(d.handle, s.renderPass, nullptr);
    s.pipeline = VK_NULL_HANDLE;
    s.renderPass = VK_NULL_HANDLE;
    s.built = false;
}

bool BuildPipeline(Device& d, Swapchain& s)
{
    VkPipelineShaderStageCreateInfo stages[2]{};
    VkSpecializationMapEntry entry{0, 0, sizeof(VkBool32)};
    const VkBool32 srgb = s.srgb ? VK_TRUE : VK_FALSE;
    VkSpecializationInfo spec{1, &entry, sizeof(srgb), &srgb};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = d.vert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = d.frag;
    stages[1].pName = "main";
    stages[1].pSpecializationInfo = &spec;

    VkVertexInputBindingDescription bind{0, sizeof(ImDrawVert), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(ImDrawVert, pos))},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<uint32_t>(offsetof(ImDrawVert, uv))},
        {2, 0, VK_FORMAT_R8G8B8A8_UNORM, static_cast<uint32_t>(offsetof(ImDrawVert, col))},
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &bind;
    vi.vertexAttributeDescriptionCount = 3;
    vi.pVertexAttributeDescriptions = attrs;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState att{};
    att.blendEnable = VK_TRUE;
    att.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    att.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    att.colorBlendOp = VK_BLEND_OP_ADD;
    att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    att.alphaBlendOp = VK_BLEND_OP_ADD;
    att.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                         VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &att;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;

    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = d.pipeLayout;
    gp.renderPass = s.renderPass;
    return d.f.CreateGraphicsPipelines(d.handle, VK_NULL_HANDLE, 1, &gp, nullptr, &s.pipeline) == VK_SUCCESS;
}

bool BuildSwapchain(Device& d, Swapchain& s)
{
    if (s.built)
        return true;
    if (s.broken || !BuildBase(d))
        return false;
    uint32_t count = 0;
    if (d.f.GetSwapchainImagesKHR(d.handle, s.handle, &count, nullptr) != VK_SUCCESS || count == 0 || count > 16)
        return false;
    s.images.resize(count);
    if (d.f.GetSwapchainImagesKHR(d.handle, s.handle, &count, s.images.data()) != VK_SUCCESS)
        return false;

    VkAttachmentDescription a{};
    a.format = s.format;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; 
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &a;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    rp.dependencyCount = 1;
    rp.pDependencies = &dep;
    if (d.f.CreateRenderPass(d.handle, &rp, nullptr, &s.renderPass) != VK_SUCCESS || !BuildPipeline(d, s))
    {
        DestroySwapchainObjects(d, s);
        s.broken = true;
        return false;
    }

    s.views.assign(count, VK_NULL_HANDLE);
    s.framebuffers.assign(count, VK_NULL_HANDLE);
    s.frames.resize(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = s.images[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = s.format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fi.renderPass = s.renderPass;
        fi.attachmentCount = 1;
        fi.width = s.extent.width;
        fi.height = s.extent.height;
        fi.layers = 1;
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkSemaphoreCreateInfo sc{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (d.f.CreateImageView(d.handle, &vi, nullptr, &s.views[i]) != VK_SUCCESS ||
            (fi.pAttachments = &s.views[i], d.f.CreateFramebuffer(d.handle, &fi, nullptr, &s.framebuffers[i])) !=
                VK_SUCCESS ||
            d.f.CreateFence(d.handle, &fc, nullptr, &s.frames[i].fence) != VK_SUCCESS ||
            d.f.CreateSemaphore(d.handle, &sc, nullptr, &s.frames[i].done) != VK_SUCCESS)
        {
            DestroySwapchainObjects(d, s);
            s.broken = true;
            return false;
        }
    }
    s.built = true;
    return true;
}

bool EnsureCommandBuffer(Device& d, Frame& fr, uint32_t family)
{
    if (fr.pool && fr.poolFamily == family)
        return d.f.ResetCommandPool(d.handle, fr.pool, 0) == VK_SUCCESS;
    if (fr.pool)
        d.f.DestroyCommandPool(d.handle, fr.pool, nullptr);
    fr.pool = VK_NULL_HANDLE;
    fr.cmd = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pi.queueFamilyIndex = family;
    if (d.f.CreateCommandPool(d.handle, &pi, nullptr, &fr.pool) != VK_SUCCESS)
        return false;
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = fr.pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    if (d.f.AllocateCommandBuffers(d.handle, &ai, &fr.cmd) != VK_SUCCESS)
        return false;
    
    if (d.setLoaderData && d.setLoaderData(d.handle, fr.cmd) != VK_SUCCESS)
        return false;
    fr.poolFamily = family;
    return true;
}

void Barrier(Device& d, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags srcA,
             VkAccessFlags dstA, VkPipelineStageFlags srcS, VkPipelineStageFlags dstS)
{
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = from;
    b.newLayout = to;
    b.srcAccessMask = srcA;
    b.dstAccessMask = dstA;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    d.f.CmdPipelineBarrier(cb, srcS, dstS, 0, 0, nullptr, 0, nullptr, 1, &b);
}

bool RecordUpload(Device& d, Frame& fr, VkCommandBuffer cb, Texture& t)
{
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {t.width, t.height, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (d.f.CreateImage(d.handle, &ii, nullptr, &t.image) != VK_SUCCESS)
        return false;
    t.owner = &d;
    VkMemoryRequirements req{};
    d.f.GetImageMemoryRequirements(d.handle, t.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = FindMemory(d, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX)
        ai.memoryTypeIndex = FindMemory(d, req.memoryTypeBits, 0);
    if (d.f.AllocateMemory(d.handle, &ai, nullptr, &t.memory) != VK_SUCCESS ||
        d.f.BindImageMemory(d.handle, t.image, t.memory, 0) != VK_SUCCESS)
        return false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = t.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (d.f.CreateImageView(d.handle, &vi, nullptr, &t.view) != VK_SUCCESS)
        return false;
    VkDescriptorSetAllocateInfo dsa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dsa.descriptorPool = d.pool;
    dsa.descriptorSetCount = 1;
    dsa.pSetLayouts = &d.setLayout;
    if (d.f.AllocateDescriptorSets(d.handle, &dsa, &t.set) != VK_SUCCESS)
    {
        t.set = VK_NULL_HANDLE;
        return false;
    }
    VkDescriptorImageInfo di{d.sampler, t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = t.set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &di;
    d.f.UpdateDescriptorSets(d.handle, 1, &w, 0, nullptr);

    Buffer staging;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(t.width) * t.height * 4;
    if (!CreateBuffer(d, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging))
        return false;
    std::memcpy(staging.mapped, t.pixels.data(), static_cast<size_t>(bytes));
    fr.staging.push_back(staging);

    Barrier(d, cb, t.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {t.width, t.height, 1};
    d.f.CmdCopyBufferToImage(cb, staging.buffer, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    Barrier(d, cb, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
    t.ready = true;
    return true;
}

void ProcessTextures(Device& d, Frame& fr, VkCommandBuffer cb, uint64_t now)
{
    std::lock_guard<std::mutex> lock(g_texMu);
    for (size_t i = 0; i < g_textures.size();)
    {
        Texture* t = g_textures[i];
        if (t->released && now >= t->releasedAt + kReleaseDelay)
        {
            if (t->owner)
                FreeTextureGpu(*t->owner, *t);
            delete t;
            g_textures[i] = g_textures.back();
            g_textures.pop_back();
            continue;
        }
        if (!t->released && !t->ready && t->width && t->height)
        {
            if (t->owner)
                FreeTextureGpu(*t->owner, *t); 
            if (!RecordUpload(d, fr, cb, *t))
            {
                FreeTextureGpu(d, *t);
                SetError("texture upload failed");
            }
        }
        ++i;
    }
}

void SetupState(Device& d, Swapchain& s, Frame& fr, VkCommandBuffer cb, const ImDrawData* dd)
{
    d.f.CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    VkDeviceSize off = 0;
    d.f.CmdBindVertexBuffers(cb, 0, 1, &fr.vtx.buffer, &off);
    d.f.CmdBindIndexBuffer(cb, fr.idx.buffer, 0, sizeof(ImDrawIdx) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    VkViewport vp{0, 0, static_cast<float>(s.extent.width), static_cast<float>(s.extent.height), 0, 1};
    d.f.CmdSetViewport(cb, 0, 1, &vp);
    float pc[4];
    pc[0] = 2.0f / dd->DisplaySize.x;
    pc[1] = 2.0f / dd->DisplaySize.y;
    pc[2] = -1.0f - dd->DisplayPos.x * pc[0];
    pc[3] = -1.0f - dd->DisplayPos.y * pc[1];
    d.f.CmdPushConstants(cb, d.pipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(pc), pc);
}

bool EnsureBuffer(Device& d, Buffer& b, VkDeviceSize need, VkBufferUsageFlags usage)
{
    if (b.buffer && b.size >= need)
        return true;
    DestroyBuffer(d, b);
    return CreateBuffer(d, std::max<VkDeviceSize>(need + need / 2, 64 * 1024), usage, b);
}

void RecordDraw(Device& d, Swapchain& s, uint32_t image, Frame& fr, VkCommandBuffer cb, const ImDrawData* dd)
{
    if (!dd || dd->TotalVtxCount <= 0 || dd->DisplaySize.x <= 0 || dd->DisplaySize.y <= 0)
        return;
    const VkDeviceSize vb = static_cast<VkDeviceSize>(dd->TotalVtxCount) * sizeof(ImDrawVert);
    const VkDeviceSize ib = static_cast<VkDeviceSize>(dd->TotalIdxCount) * sizeof(ImDrawIdx);
    if (!EnsureBuffer(d, fr.vtx, vb, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !EnsureBuffer(d, fr.idx, ib, VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
    {
        SetError("vertex/index buffer allocation failed");
        return;
    }
    auto* vdst = static_cast<ImDrawVert*>(fr.vtx.mapped);
    auto* idst = static_cast<ImDrawIdx*>(fr.idx.mapped);
    for (int n = 0; n < dd->CmdListsCount; ++n)
    {
        const ImDrawList* l = dd->CmdLists[n];
        std::memcpy(vdst, l->VtxBuffer.Data, l->VtxBuffer.Size * sizeof(ImDrawVert));
        std::memcpy(idst, l->IdxBuffer.Data, l->IdxBuffer.Size * sizeof(ImDrawIdx));
        vdst += l->VtxBuffer.Size;
        idst += l->IdxBuffer.Size;
    }

    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = s.renderPass;
    rb.framebuffer = s.framebuffers[image];
    rb.renderArea.extent = s.extent;
    d.f.CmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
    SetupState(d, s, fr, cb, dd);

    const ImVec2 clipOff = dd->DisplayPos;
    const ImVec2 clipScale = dd->FramebufferScale;
    const float fbW = static_cast<float>(s.extent.width), fbH = static_cast<float>(s.extent.height);
    VkDescriptorSet bound = VK_NULL_HANDLE;
    int vtxBase = 0, idxBase = 0;
    for (int n = 0; n < dd->CmdListsCount; ++n)
    {
        const ImDrawList* l = dd->CmdLists[n];
        for (int c = 0; c < l->CmdBuffer.Size; ++c)
        {
            const ImDrawCmd& cmd = l->CmdBuffer[c];
            if (cmd.UserCallback)
            {
                if (cmd.UserCallback == ImDrawCallback_ResetRenderState)
                {
                    SetupState(d, s, fr, cb, dd);
                    bound = VK_NULL_HANDLE;
                }
                else
                    cmd.UserCallback(l, &cmd);
                continue;
            }
            float x0 = (cmd.ClipRect.x - clipOff.x) * clipScale.x;
            float y0 = (cmd.ClipRect.y - clipOff.y) * clipScale.y;
            float x1 = (cmd.ClipRect.z - clipOff.x) * clipScale.x;
            float y1 = (cmd.ClipRect.w - clipOff.y) * clipScale.y;
            x0 = std::max(x0, 0.f);
            y0 = std::max(y0, 0.f);
            x1 = std::min(x1, fbW);
            y1 = std::min(y1, fbH);
            if (x1 <= x0 || y1 <= y0)
                continue;
            auto* tex = static_cast<Texture*>(cmd.GetTexID());
            if (!tex || !tex->ready || !tex->set || tex->owner != &d)
                continue; 
            if (tex->set != bound)
            {
                d.f.CmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d.pipeLayout, 0, 1, &tex->set, 0,
                                          nullptr);
                bound = tex->set;
            }
            VkRect2D sc{{static_cast<int32_t>(x0), static_cast<int32_t>(y0)},
                        {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
            d.f.CmdSetScissor(cb, 0, 1, &sc);
            d.f.CmdDrawIndexed(cb, cmd.ElemCount, 1, cmd.IdxOffset + idxBase,
                               static_cast<int32_t>(cmd.VtxOffset) + vtxBase, 0);
        }
        vtxBase += l->VtxBuffer.Size;
        idxBase += l->IdxBuffer.Size;
    }
    d.f.CmdEndRenderPass(cb);
}

void Hook_DeviceCreated(const OrionVkDeviceInfo* info)
{
    if (!info || !info->device || !info->nextGetDeviceProcAddr || !info->nextGetInstanceProcAddr)
        return;
    auto* d = new Device;
    d->instance = info->instance;
    d->phys = info->physicalDevice;
    d->handle = info->device;
    d->setLoaderData = info->setDeviceLoaderData;
    bool ok = true;
#define LOAD(n)                                                                                                        \
    d->f.n = reinterpret_cast<PFN_vk##n>(info->nextGetDeviceProcAddr(info->device, "vk" #n));                          \
    ok = ok && d->f.n != nullptr;
    ORION_DEVICE_FNS(LOAD)
#undef LOAD
    d->f.GetPhysicalDeviceMemoryProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(
        info->nextGetInstanceProcAddr(info->instance, "vkGetPhysicalDeviceMemoryProperties"));
    d->f.GetPhysicalDeviceQueueFamilyProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
        info->nextGetInstanceProcAddr(info->instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
    if (!ok || !d->f.GetPhysicalDeviceMemoryProperties || !d->f.GetPhysicalDeviceQueueFamilyProperties)
    {
        SetError("device entry points missing (swapchain extension not enabled?)");
        delete d;
        return;
    }
    d->f.GetPhysicalDeviceMemoryProperties(d->phys, &d->mem);
    uint32_t n = 0;
    d->f.GetPhysicalDeviceQueueFamilyProperties(d->phys, &n, nullptr);
    d->families.resize(n);
    d->f.GetPhysicalDeviceQueueFamilyProperties(d->phys, &n, d->families.data());
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    g_devices[d->handle] = d;
}

void Hook_DeviceDestroyed(VkDevice device)
{
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    auto it = g_devices.find(device);
    if (it == g_devices.end())
        return;
    Device* d = it->second;
    d->f.DeviceWaitIdle(d->handle);
    for (auto& [h, s] : d->swapchains)
    {
        DestroySwapchainObjects(*d, *s);
        delete s;
    }
    d->swapchains.clear();
    {
        std::lock_guard<std::mutex> tl(g_texMu);
        for (Texture* t : g_textures)
            if (t->owner == d)
                FreeTextureGpu(*d, *t); 
    }
    if (d->pool)
        d->f.DestroyDescriptorPool(d->handle, d->pool, nullptr);
    if (d->pipeLayout)
        d->f.DestroyPipelineLayout(d->handle, d->pipeLayout, nullptr);
    if (d->setLayout)
        d->f.DestroyDescriptorSetLayout(d->handle, d->setLayout, nullptr);
    if (d->sampler)
        d->f.DestroySampler(d->handle, d->sampler, nullptr);
    if (d->vert)
        d->f.DestroyShaderModule(d->handle, d->vert, nullptr);
    if (d->frag)
        d->f.DestroyShaderModule(d->handle, d->frag, nullptr);
    for (auto qi = g_queueOwner.begin(); qi != g_queueOwner.end();)
        qi = qi->second == d ? g_queueOwner.erase(qi) : std::next(qi);
    g_devices.erase(it);
    delete d;
}

void Hook_QueueObtained(VkDevice device, VkQueue queue, uint32_t family, uint32_t)
{
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    auto it = g_devices.find(device);
    if (it == g_devices.end())
        return;
    it->second->queues[queue] = family;
    g_queueOwner[queue] = it->second;
}

void Hook_SwapchainCreated(VkDevice device, VkSwapchainKHR sc, const VkSwapchainCreateInfoKHR* ci)
{
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    auto it = g_devices.find(device);
    if (it == g_devices.end() || !ci)
        return;
    auto* s = new Swapchain;
    s->handle = sc;
    s->format = ci->imageFormat;
    s->extent = ci->imageExtent;
    s->srgb = IsSrgb(ci->imageFormat);
    s->broken = !(ci->imageUsage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) || ci->imageArrayLayers != 1;
    it->second->swapchains[sc] = s;
}

void Hook_SwapchainDestroyed(VkDevice device, VkSwapchainKHR sc)
{
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    auto it = g_devices.find(device);
    if (it == g_devices.end())
        return;
    auto si = it->second->swapchains.find(sc);
    if (si == it->second->swapchains.end())
        return;
    DestroySwapchainObjects(*it->second, *si->second);
    delete si->second;
    it->second->swapchains.erase(si);
}

VkResult Hook_Present(VkQueue queue, const VkPresentInfoKHR* info, PFN_vkQueuePresentKHR next)
{
    const uint64_t now = ++g_presents;
    FrameCallback cb = g_callback.load();
    std::unique_lock<std::recursive_mutex> lock(g_mu);
    auto qi = g_queueOwner.find(queue);
    if (!cb || !info || qi == g_queueOwner.end())
    {
        lock.unlock();
        ++g_passthrough;
        return next(queue, info);
    }
    Device& d = *qi->second;

    
    VkQueue subQueue = queue;
    uint32_t family = d.queues[queue];
    if (family >= d.families.size() || !(d.families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT))
    {
        subQueue = VK_NULL_HANDLE;
        for (auto& [q, fam] : d.queues)
            if (fam < d.families.size() && (d.families[fam].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            {
                subQueue = q;
                family = fam;
                break;
            }
        if (!subQueue)
        {
            lock.unlock();
            ++g_passthrough;
            return next(queue, info);
        }
    }

    
    Swapchain* first = nullptr;
    for (uint32_t i = 0; i < info->swapchainCount && !first; ++i)
    {
        auto si = d.swapchains.find(info->pSwapchains[i]);
        if (si != d.swapchains.end() && !si->second->broken)
            first = si->second;
    }
    if (!first)
    {
        lock.unlock();
        ++g_passthrough;
        return next(queue, info);
    }
    FrameInfo fi;
    fi.width = first->extent.width;
    fi.height = first->extent.height;
    fi.imageCount = static_cast<uint32_t>(first->images.empty() ? 0 : first->images.size());
    fi.format = first->format;
    fi.srgb = first->srgb;
    fi.frame = now;
    g_w = fi.width;
    g_h = fi.height;
    const bool draw = cb(fi);
    const ImDrawData* dd = draw ? ImGui::GetDrawData() : nullptr;

    std::vector<VkSemaphore> waits;
    bool waitsConsumed = false;
    for (uint32_t i = 0; i < info->swapchainCount; ++i)
    {
        auto si = d.swapchains.find(info->pSwapchains[i]);
        if (si == d.swapchains.end())
            continue;
        Swapchain& s = *si->second;
        if (!BuildSwapchain(d, s))
            continue;
        const uint32_t image = info->pImageIndices[i];
        if (image >= s.frames.size())
            continue;
        Frame& fr = s.frames[image];
        if (fr.submitted)
        {
            if (d.f.WaitForFences(d.handle, 1, &fr.fence, VK_TRUE, 1000000000ull) != VK_SUCCESS)
            {
                SetError("overlay fence timeout");
                continue; 
            }
            d.f.ResetFences(d.handle, 1, &fr.fence);
            fr.submitted = false;
        }
        for (auto& b : fr.staging)
            DestroyBuffer(d, b);
        fr.staging.clear();
        if (!EnsureCommandBuffer(d, fr, family))
        {
            SetError("command buffer allocation failed");
            continue;
        }
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (d.f.BeginCommandBuffer(fr.cmd, &bi) != VK_SUCCESS)
            continue;
        ProcessTextures(d, fr, fr.cmd, now);
        RecordDraw(d, s, image, fr, fr.cmd, dd);
        if (d.f.EndCommandBuffer(fr.cmd) != VK_SUCCESS)
            continue;

        std::vector<VkPipelineStageFlags> stages;
        VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        if (!waitsConsumed)
        {
            stages.assign(info->waitSemaphoreCount, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
            sub.waitSemaphoreCount = info->waitSemaphoreCount;
            sub.pWaitSemaphores = info->pWaitSemaphores;
            sub.pWaitDstStageMask = stages.data();
        }
        sub.commandBufferCount = 1;
        sub.pCommandBuffers = &fr.cmd;
        sub.signalSemaphoreCount = 1;
        sub.pSignalSemaphores = &fr.done;
        const VkResult r = d.f.QueueSubmit(subQueue, 1, &sub, fr.fence);
        if (r != VK_SUCCESS)
        {
            SetError("vkQueueSubmit failed: " + std::to_string(r));
            if (r == VK_ERROR_DEVICE_LOST)
                break;
            continue;
        }
        fr.submitted = true;
        waitsConsumed = true;
        waits.push_back(fr.done);
    }
    lock.unlock();

    if (!waitsConsumed)
    {
        ++g_passthrough;
        return next(queue, info);
    }
    ++g_drawn;
    VkPresentInfoKHR mine = *info;
    mine.waitSemaphoreCount = static_cast<uint32_t>(waits.size());
    mine.pWaitSemaphores = waits.data();
    return next(queue, &mine);
}

const OrionVkHooks kHooks = {
    ORION_VK_ABI_VERSION, &Hook_DeviceCreated,      &Hook_DeviceDestroyed, &Hook_QueueObtained,
    &Hook_SwapchainCreated, &Hook_SwapchainDestroyed, &Hook_Present,
};

std::string JsonEscape(const std::string& s)
{
    std::string o;
    for (char c : s)
    {
        if (c == '"' || c == '\\')
            o += '\\';
        if (static_cast<unsigned char>(c) < 0x20)
            continue;
        o += c;
    }
    return o;
}

bool WriteAtomic(const std::string& path, const void* data, size_t size, mode_t mode, std::string& err)
{
    const std::string tmp = path + ".tmp." + std::to_string(getpid());
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0)
    {
        err = "open " + tmp + ": " + std::strerror(errno);
        return false;
    }
    const auto* p = static_cast<const uint8_t*>(data);
    size_t left = size;
    while (left)
    {
        const ssize_t w = ::write(fd, p, left);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
        {
            err = "write " + tmp + ": " + std::strerror(errno);
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        p += w;
        left -= static_cast<size_t>(w);
    }
    ::fsync(fd);
    ::close(fd);
    
    if (::rename(tmp.c_str(), path.c_str()) != 0)
    {
        err = "rename " + path + ": " + std::strerror(errno);
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

bool WriteManifestAndEnv(const std::string& dir, const std::string& soPath, std::string& err)
{
    const std::string manifest =
        "{\n"
        "  \"file_format_version\": \"1.2.0\",\n"
        "  \"layer\": {\n"
        "    \"name\": \"VK_LAYER_ORION_overlay\",\n"
        "    \"type\": \"GLOBAL\",\n"
        "    \"library_path\": \"" +
        JsonEscape(soPath) +
        "\",\n"
        "    \"api_version\": \"1.3.278\",\n"
        "    \"implementation_version\": \"1\",\n"
        "    \"description\": \"Orion overlay\",\n"
        "    \"functions\": { \"vkNegotiateLoaderLayerInterfaceVersion\": \"OrionLayer_NegotiateLoaderLayerInterfaceVersion\" },\n"
        "    \"enable_environment\": { \"ORION_VKLAYER\": \"1\" },\n"
        "    \"disable_environment\": { \"DISABLE_ORION_VKLAYER\": \"1\" }\n"
        "  }\n"
        "}\n";
    if (!WriteAtomic(dir + "/orion_vklayer.json", manifest.data(), manifest.size(), 0644, err))
        return false;
    std::string paths = dir;
    if (const char* old = std::getenv("VK_ADD_IMPLICIT_LAYER_PATH"); old && *old)
        if (std::string(old).find(dir) == std::string::npos)
            paths += ":" + std::string(old);
    setenv("VK_ADD_IMPLICIT_LAYER_PATH", paths.c_str(), 1);
    setenv("ORION_VKLAYER", "1", 1);
    return true;
}

bool MkdirP(const std::string& dir)
{
    std::string cur;
    for (size_t i = 0; i <= dir.size(); ++i)
    {
        if (i == dir.size() || dir[i] == '/')
        {
            if (!cur.empty() && ::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST)
                return false;
        }
        if (i < dir.size())
            cur += dir[i];
    }
    return true;
}
} 

void set_frame_callback(FrameCallback cb)
{
    g_callback = cb;
}

void new_frame()
{
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "orion_vulkan_layer";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    if (!g_fontTex || g_fontsDirty.exchange(false) || !io.Fonts->IsBuilt() || io.Fonts->TexID != g_fontTex)
    {
        unsigned char* px = nullptr;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
        void* old = g_fontTex;
        g_fontTex = px && w > 0 && h > 0 ? create_texture(px, static_cast<uint32_t>(w), static_cast<uint32_t>(h)) : nullptr;
        io.Fonts->SetTexID(g_fontTex);
        if (old)
            release_texture(old);
    }
}

void invalidate_fonts()
{
    g_fontsDirty = true;
}

void* create_texture(const void* rgba, uint32_t width, uint32_t height)
{
    if (!rgba || width == 0 || height == 0 || width > 16384 || height > 16384)
        return nullptr;
    auto* t = new Texture;
    t->width = width;
    t->height = height;
    const size_t bytes = static_cast<size_t>(width) * height * 4;
    t->pixels.assign(static_cast<const uint8_t*>(rgba), static_cast<const uint8_t*>(rgba) + bytes);
    std::lock_guard<std::mutex> lock(g_texMu);
    g_textures.push_back(t);
    return t;
}

void release_texture(void* texture)
{
    if (!texture)
        return;
    std::lock_guard<std::mutex> lock(g_texMu);
    for (Texture* t : g_textures)
        if (t == texture && !t->released)
        {
            t->released = true;
            t->releasedAt = g_presents.load();
            t->pixels.clear();
            t->pixels.shrink_to_fit();
            return;
        }
}

Stats stats()
{
    Stats s;
    {
        std::lock_guard<std::recursive_mutex> lock(g_mu);
        s.layerActive = !g_devices.empty();
        for (auto& [h, d] : g_devices)
            s.swapchain |= !d->swapchains.empty();
    }
    s.frames = g_drawn;
    s.passthrough = g_passthrough;
    s.width = g_w;
    s.height = g_h;
    std::lock_guard<std::mutex> lock(g_errMu);
    s.lastError = g_lastError;
    return s;
}

bool install_layer_from_path(const std::string& soPath, const std::string& manifestDir, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!MkdirP(manifestDir))
    {
        err = "mkdir " + manifestDir + ": " + std::strerror(errno);
        return false;
    }
    return WriteManifestAndEnv(manifestDir, soPath, err);
}

} 
extern "C" const OrionVkHooks* orion_vk_hooks(void);
namespace sober::port::vk_overlay
{
#ifndef SOBER_VK_OVERLAY_NO_PATHS

std::string SonameOf(const void* addr)
{
    Dl_info info{};
    struct link_map* lm = nullptr;
    if (!dladdr1(addr, &info, reinterpret_cast<void**>(&lm), RTLD_DL_LINKMAP) || !lm || !lm->l_ld)
        return {};
    const char* strtab = nullptr;
    ElfW(Xword) soname = 0;
    bool haveSoname = false;
    for (const ElfW(Dyn)* d = lm->l_ld; d->d_tag != DT_NULL; ++d)
    {
        if (d->d_tag == DT_STRTAB)
        {
            
            uintptr_t v = d->d_un.d_ptr;
            if (v < lm->l_addr)
                v += lm->l_addr;
            strtab = reinterpret_cast<const char*>(v);
        }
        else if (d->d_tag == DT_SONAME)
        {
            soname = d->d_un.d_val;
            haveSoname = true;
        }
    }
    return strtab && haveSoname ? std::string(strtab + soname) : std::string();
}

bool install_layer_self(std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!dlsym(RTLD_DEFAULT, "OrionLayer_NegotiateLoaderLayerInterfaceVersion"))
    {
        err = "layer entry points are not exported from the module";
        return false;
    }
    
    
    
    const std::string soname = SonameOf(reinterpret_cast<const void*>(&orion_vk_hooks));
    if (soname.empty() || soname.find('/') != std::string::npos)
    {
        err = "module has no DT_SONAME";
        return false;
    }
    const std::string dir = ::sober::port::data_dir() + "/vklayer";
    if (!MkdirP(dir))
    {
        err = "mkdir " + dir + ": " + std::strerror(errno);
        return false;
    }
    return WriteManifestAndEnv(dir, soname, err);
}

bool install_layer(const void* layerSo, size_t size, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!layerSo || size < 64 || std::memcmp(layerSo, "\x7f" "ELF", 4) != 0)
    {
        err = "embedded layer image is missing or not ELF";
        return false;
    }
    const std::string dir = ::sober::port::data_dir() + "/vklayer";
    if (!MkdirP(dir))
    {
        err = "mkdir " + dir + ": " + std::strerror(errno);
        return false;
    }
    
    
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < size; ++i)
        h = (h ^ static_cast<const uint8_t*>(layerSo)[i]) * 1099511628211ull;
    char name[64];
    std::snprintf(name, sizeof(name), "liborion_vklayer-%016llx.so", static_cast<unsigned long long>(h));
    const std::string so = dir + "/" + name;
    struct stat st{};
    if (::stat(so.c_str(), &st) != 0 || static_cast<size_t>(st.st_size) != size)
        if (!WriteAtomic(so, layerSo, size, 0755, err))
            return false;
    return WriteManifestAndEnv(dir, so, err);
}
#endif
} 

extern "C" __attribute__((visibility("default"))) const OrionVkHooks* orion_vk_hooks(void)
{
    return &sober::port::vk_overlay::kHooks;
}
