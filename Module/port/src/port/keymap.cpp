#include "port/keymap.hpp"

#include <linux/input-event-codes.h>

#include <array>

namespace sober::port::keymap
{
namespace
{
struct Pair
{
    uint8_t vk;
    uint16_t evdev;
    const char* name;
};

constexpr Pair kPairs[] = {
    {0x08, KEY_BACKSPACE, "Backspace"},
    {0x09, KEY_TAB, "Tab"},
    {0x0C, KEY_KP5, "Clear"},
    {0x0D, KEY_ENTER, "Enter"},
    {0x13, KEY_PAUSE, "Pause"},
    {0x14, KEY_CAPSLOCK, "Caps Lock"},
    {0x1B, KEY_ESC, "Escape"},
    {0x20, KEY_SPACE, "Space"},
    {0x21, KEY_PAGEUP, "PageUp"},
    {0x22, KEY_PAGEDOWN, "PageDown"},
    {0x23, KEY_END, "End"},
    {0x24, KEY_HOME, "Home"},
    {0x25, KEY_LEFT, "Left"},
    {0x26, KEY_UP, "Up"},
    {0x27, KEY_RIGHT, "Right"},
    {0x28, KEY_DOWN, "Down"},
    {0x2C, KEY_SYSRQ, "Print Screen"},
    {0x2D, KEY_INSERT, "Insert"},
    {0x2E, KEY_DELETE, "Delete"},
    {0x30, KEY_0, "0"},
    {0x31, KEY_1, "1"},
    {0x32, KEY_2, "2"},
    {0x33, KEY_3, "3"},
    {0x34, KEY_4, "4"},
    {0x35, KEY_5, "5"},
    {0x36, KEY_6, "6"},
    {0x37, KEY_7, "7"},
    {0x38, KEY_8, "8"},
    {0x39, KEY_9, "9"},
    {0x41, KEY_A, "A"},
    {0x42, KEY_B, "B"},
    {0x43, KEY_C, "C"},
    {0x44, KEY_D, "D"},
    {0x45, KEY_E, "E"},
    {0x46, KEY_F, "F"},
    {0x47, KEY_G, "G"},
    {0x48, KEY_H, "H"},
    {0x49, KEY_I, "I"},
    {0x4A, KEY_J, "J"},
    {0x4B, KEY_K, "K"},
    {0x4C, KEY_L, "L"},
    {0x4D, KEY_M, "M"},
    {0x4E, KEY_N, "N"},
    {0x4F, KEY_O, "O"},
    {0x50, KEY_P, "P"},
    {0x51, KEY_Q, "Q"},
    {0x52, KEY_R, "R"},
    {0x53, KEY_S, "S"},
    {0x54, KEY_T, "T"},
    {0x55, KEY_U, "U"},
    {0x56, KEY_V, "V"},
    {0x57, KEY_W, "W"},
    {0x58, KEY_X, "X"},
    {0x59, KEY_Y, "Y"},
    {0x5A, KEY_Z, "Z"},
    {0x5B, KEY_LEFTMETA, "Left Super"},
    {0x5C, KEY_RIGHTMETA, "Right Super"},
    {0x5D, KEY_COMPOSE, "Menu"},
    {0x60, KEY_KP0, "Num 0"},
    {0x61, KEY_KP1, "Num 1"},
    {0x62, KEY_KP2, "Num 2"},
    {0x63, KEY_KP3, "Num 3"},
    {0x64, KEY_KP4, "Num 4"},
    {0x65, KEY_KP5, "Num 5"},
    {0x66, KEY_KP6, "Num 6"},
    {0x67, KEY_KP7, "Num 7"},
    {0x68, KEY_KP8, "Num 8"},
    {0x69, KEY_KP9, "Num 9"},
    {0x6A, KEY_KPASTERISK, "Num *"},
    {0x6B, KEY_KPPLUS, "Num +"},
    {0x6D, KEY_KPMINUS, "Num -"},
    {0x6E, KEY_KPDOT, "Num ."},
    {0x6F, KEY_KPSLASH, "Num /"},
    {0x70, KEY_F1, "F1"},
    {0x71, KEY_F2, "F2"},
    {0x72, KEY_F3, "F3"},
    {0x73, KEY_F4, "F4"},
    {0x74, KEY_F5, "F5"},
    {0x75, KEY_F6, "F6"},
    {0x76, KEY_F7, "F7"},
    {0x77, KEY_F8, "F8"},
    {0x78, KEY_F9, "F9"},
    {0x79, KEY_F10, "F10"},
    {0x7A, KEY_F11, "F11"},
    {0x7B, KEY_F12, "F12"},
    {0x7C, KEY_F13, "F13"},
    {0x7D, KEY_F14, "F14"},
    {0x7E, KEY_F15, "F15"},
    {0x7F, KEY_F16, "F16"},
    {0x80, KEY_F17, "F17"},
    {0x81, KEY_F18, "F18"},
    {0x82, KEY_F19, "F19"},
    {0x83, KEY_F20, "F20"},
    {0x84, KEY_F21, "F21"},
    {0x85, KEY_F22, "F22"},
    {0x86, KEY_F23, "F23"},
    {0x87, KEY_F24, "F24"},
    {0x90, KEY_NUMLOCK, "Num Lock"},
    {0x91, KEY_SCROLLLOCK, "Scroll Lock"},
    {0xA0, KEY_LEFTSHIFT, "Left Shift"},
    {0xA1, KEY_RIGHTSHIFT, "Right Shift"},
    {0xA2, KEY_LEFTCTRL, "Left Ctrl"},
    {0xA3, KEY_RIGHTCTRL, "Right Ctrl"},
    {0xA4, KEY_LEFTALT, "Left Alt"},
    {0xA5, KEY_RIGHTALT, "Right Alt"},
    {0xAD, KEY_MUTE, "Mute"},
    {0xAE, KEY_VOLUMEDOWN, "Volume Down"},
    {0xAF, KEY_VOLUMEUP, "Volume Up"},
    {0xB0, KEY_NEXTSONG, "Next Track"},
    {0xB1, KEY_PREVIOUSSONG, "Previous Track"},
    {0xB2, KEY_STOPCD, "Stop"},
    {0xB3, KEY_PLAYPAUSE, "Play/Pause"},
    {0xBA, KEY_SEMICOLON, ";"},
    {0xBB, KEY_EQUAL, "="},
    {0xBC, KEY_COMMA, ","},
    {0xBD, KEY_MINUS, "-"},
    {0xBE, KEY_DOT, "."},
    {0xBF, KEY_SLASH, "/"},
    {0xC0, KEY_GRAVE, "~"},
    {0xDB, KEY_LEFTBRACE, "["},
    {0xDC, KEY_BACKSLASH, "\\"},
    {0xDD, KEY_RIGHTBRACE, "]"},
    {0xDE, KEY_APOSTROPHE, "'"},
    {0xE2, KEY_102ND, "<>"},
};

constexpr Pair kGeneric[] = {
    {0x10, KEY_LEFTSHIFT, "Shift"},
    {0x11, KEY_LEFTCTRL, "Ctrl"},
    {0x12, KEY_LEFTALT, "Alt"},
};
} 

uint32_t vk_to_evdev(uint32_t vk)
{
    for (const auto& p : kGeneric)
        if (p.vk == vk)
            return p.evdev;
    for (const auto& p : kPairs)
        if (p.vk == vk)
            return p.evdev;
    return kNone;
}

uint32_t evdev_to_vk(uint32_t evdev)
{
    if (evdev == KEY_KP5)
        return 0x65; 
    if (evdev == KEY_KPENTER)
        return 0x0D;
    for (const auto& p : kPairs)
        if (p.evdev == evdev)
            return p.vk;
    return kNone;
}

const char* evdev_name(uint32_t evdev)
{
    if (evdev == KEY_KP5)
        return "Num 5";
    for (const auto& p : kPairs)
        if (p.evdev == evdev)
            return p.name;
    return nullptr;
}
} 
