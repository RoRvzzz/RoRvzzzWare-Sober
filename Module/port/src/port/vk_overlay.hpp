#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sober::port::vk_overlay
{
struct FrameInfo
{
    uint32_t width = 0, height = 0; 
    uint32_t imageCount = 0;
    int format = 0;     
    bool srgb = false;  
    uint64_t frame = 0; 
};

using FrameCallback = bool (*)(const FrameInfo& info);
void set_frame_callback(FrameCallback cb);

void new_frame();

void invalidate_fonts();

void* create_texture(const void* rgba, uint32_t width, uint32_t height);
void release_texture(void* texture); 

struct Stats
{
    bool layerActive = false; 
    bool swapchain = false;
    uint64_t frames = 0;      
    uint64_t passthrough = 0; 
    uint32_t width = 0, height = 0;
    std::string lastError;
};
Stats stats();

bool install_layer(const void* layerSo, size_t size, std::string* error = nullptr);

bool install_layer_self(std::string* error = nullptr);

bool install_layer_from_path(const std::string& soPath, const std::string& manifestDir, std::string* error = nullptr);
} 
