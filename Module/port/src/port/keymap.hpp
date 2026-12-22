#pragma once

#include <cstdint>

namespace sober::port::keymap
{
constexpr uint32_t kNone = 0;

uint32_t vk_to_evdev(uint32_t vk);

uint32_t evdev_to_vk(uint32_t evdev);

const char* evdev_name(uint32_t evdev);
} 
