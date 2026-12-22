#pragma once

#include "core/globals.hpp"
#include "core/roblox/offsets/update.hpp"

#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace module::core::graphics
{
struct c_graphics
{
    static float dpi_scale;
    static bool show_ui;
    
    
    static int vsync_override;
    static std::atomic<bool> capturing_toggle_key;

    static UINT get_toggle_key();
    static void set_toggle_key(UINT vk);
    static std::string get_toggle_key_name(UINT vk);

    bool is_initialized = false;
    bool is_imgui_initialized = false;

    
    void initialize();
    bool initialize_imgui(uint32_t width, uint32_t height);

    static ImFont* get_font(int id);
    static float get_dpi_scale()
    {
        return dpi_scale;
    }
};

inline std::unique_ptr<c_graphics> graphics = std::make_unique<c_graphics>();
} 
