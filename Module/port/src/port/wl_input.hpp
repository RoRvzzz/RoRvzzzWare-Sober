#pragma once

#include <cstdint>
#include <string>

namespace sober::port::wl_input
{
bool init(std::string* error = nullptr);

struct Status
{
    bool hooked;          
    bool pointerBound;    
    bool keyboardBound;   
    bool relativeBound;   
    bool keyboardFocus;   
    bool pointerInside;   
    bool pointerLocked;   
    double x, y;          
    uint32_t heldButtons; 
    float width, height;  
};
Status status();

struct Connection
{
    void* display = nullptr; 
    void* seat = nullptr;    
    uint32_t serial = 0;
};
Connection connection();

void set_capture(bool on);
bool capture();

void set_capture_passthrough_vk(uint32_t vk);

using KeyFilter = bool (*)(uint32_t vk, uint32_t evdev, bool down);
void set_key_filter(KeyFilter filter);

struct UiEvent
{
    enum Type : uint8_t
    {
        MouseMove,
        MouseButton,
        Wheel,
        Key,
        Text,
        Focus,
        PointerLeave
    } type;
    bool down;       
    uint8_t button;  
    uint32_t vk;     
    uint32_t evdev;  
    float x, y;      
    char text[8];    
};
bool poll_ui_event(UiEvent& out);

void inject_mouse_move_abs(double x, double y);
void inject_mouse_move_rel(double dx, double dy); 
void inject_mouse_button(int button, bool down);
void inject_wheel(double notches); 
void inject_key_vk(uint32_t vk, bool down);
void inject_focus(bool focused);   
void push_focus_hold();            
void pop_focus_hold();

void set_ui_bounds(float width, float height);

std::string describe();
} 
