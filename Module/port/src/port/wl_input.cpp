#include "port/wl_input.hpp"

#include "port/wl_clipboard.hpp"

#include "port/dl_watch.hpp"
#include "port/hook.hpp"
#include "port/keymap.hpp"

#include <dlfcn.h>
#include <link.h>
#include <linux/input-event-codes.h>
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>

#include <atomic>
#include <bitset>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

namespace sober::port::wl_input
{
namespace
{
using Impl = void (**)(void);

int (*o_add_listener)(void*, Impl, void*) = nullptr;
void (*o_proxy_destroy)(void*) = nullptr;
int (*o_dispatch_pending)(void*, void*) = nullptr;
int (*o_dispatch_timeout)(void*, void*, const timespec*) = nullptr;
int (*o_dispatch_queue)(void*, void*) = nullptr; 
const char* (*p_get_class)(void*) = nullptr;
uint32_t (*p_get_version)(void*) = nullptr;
void* (*p_get_user_data)(void*) = nullptr;
std::atomic<bool> g_hooked{false};
std::string g_hookError;

enum class Kind : uint8_t
{
    None,
    Pointer,
    Keyboard,
    Relative,
    Locked
};

struct Entry
{
    void* proxy = nullptr;
    Impl impl = nullptr;
    Kind kind = Kind::None;
    bool decor = false;
};

std::mutex g_regMu;
std::vector<Entry> g_entries;

bool Lookup(void* proxy, Entry& out)
{
    std::lock_guard<std::mutex> lock(g_regMu);
    for (const auto& e : g_entries)
        if (e.proxy == proxy)
        {
            out = e;
            return true;
        }
    return false;
}

bool GameEntry(Kind k, Entry& out)
{
    std::lock_guard<std::mutex> lock(g_regMu);
    for (auto it = g_entries.rbegin(); it != g_entries.rend(); ++it)
        if (it->kind == k && !it->decor)
        {
            out = *it;
            return true;
        }
    return false;
}

std::atomic<bool> g_capture{false};
std::atomic<uint32_t> g_passVk{0};
std::atomic<KeyFilter> g_filter{nullptr};
std::atomic<bool> g_kbFocus{false}, g_ptrInside{false}, g_locked{false};
std::atomic<int> g_focusHoldCount{0};
std::atomic<double> g_x{0}, g_y{0};
std::atomic<uint32_t> g_heldButtons{0};
std::atomic<float> g_boundW{0}, g_boundH{0};

std::atomic<int> g_logicalW{0}, g_logicalH{0};
std::atomic<int> g_tlSeen{0}, g_tlVersion{0}, g_tlTapped{0};

float UiScale(bool vertical)
{
    const float bound = vertical ? g_boundH.load() : g_boundW.load();
    const int logical = vertical ? g_logicalH.load() : g_logicalW.load();
    if (bound <= 0 || logical <= 0)
        return 1.f;
    const float r = bound / static_cast<float>(logical);
    return (r >= 0.25f && r <= 8.f) ? r : 1.f; 
}
std::atomic<float> g_uiX{0}, g_uiY{0};

pthread_t g_inputThread{};
std::atomic<bool> g_haveInputThread{false};
void* g_ptrSurface = nullptr;
void* g_kbSurface = nullptr;
std::atomic<uint32_t> g_lastSerial{0}; 
std::atomic<void*> g_display{nullptr}; 
std::atomic<void*> g_seat{nullptr};    
std::bitset<768> g_keyDown;   
std::bitset<768> g_swallowed; 
uint32_t g_realDep = 0, g_realLatched = 0, g_realLocked = 0, g_realGroup = 0, g_injMods = 0;
bool g_synthInside = false;

std::mutex g_uiMu;
std::deque<UiEvent> g_ui;

void PushUi(const UiEvent& e)
{
    std::lock_guard<std::mutex> lock(g_uiMu);
    if (g_ui.size() >= 2048)
        g_ui.pop_front();
    g_ui.push_back(e);
}

void NoteInputThread()
{
    g_inputThread = pthread_self();
    g_haveInputThread.store(true, std::memory_order_release);
}

uint32_t NowMs()
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint32_t>(ts.tv_sec * 1000ull + ts.tv_nsec / 1000000ull);
}

uint64_t NowUs()
{
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000ull + ts.tv_nsec / 1000ull;
}

int32_t ToFixed(double v)
{
    return static_cast<int32_t>(std::lround(v * 256.0));
}

double FromFixed(int32_t f)
{
    return f / 256.0;
}

int ButtonIndex(uint32_t linuxButton)
{
    return linuxButton >= BTN_LEFT && linuxButton <= BTN_EXTRA ? static_cast<int>(linuxButton - BTN_LEFT) : -1;
}

struct Xkb
{
    bool loaded = false;
    void* (*context_new)(int) = nullptr;
    void (*context_unref)(void*) = nullptr;
    void* (*keymap_new_from_string)(void*, const char*, int, int) = nullptr;
    void (*keymap_unref)(void*) = nullptr;
    uint32_t (*keymap_mod_get_index)(void*, const char*) = nullptr;
    void* (*state_new)(void*) = nullptr;
    void (*state_unref)(void*) = nullptr;
    int (*state_update_mask)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
    int (*state_key_get_utf8)(void*, uint32_t, char*, size_t) = nullptr;

    void* ctx = nullptr;
    void* keymap = nullptr;
    void* state = nullptr;
} g_xkb;

bool LoadXkb()
{
    if (g_xkb.loaded)
        return true;
    void* h = dlopen("libxkbcommon.so.0", RTLD_NOW | RTLD_NOLOAD);
    if (!h)
        h = dlopen("libxkbcommon.so.0", RTLD_NOW);
    if (!h)
        return false;
#define XKB_SYM(field, name)                                                                                           \
    g_xkb.field = reinterpret_cast<decltype(g_xkb.field)>(dlsym(h, name));                                             \
    if (!g_xkb.field)                                                                                                  \
        return false;
    XKB_SYM(context_new, "xkb_context_new")
    XKB_SYM(context_unref, "xkb_context_unref")
    XKB_SYM(keymap_new_from_string, "xkb_keymap_new_from_string")
    XKB_SYM(keymap_unref, "xkb_keymap_unref")
    XKB_SYM(keymap_mod_get_index, "xkb_keymap_mod_get_index")
    XKB_SYM(state_new, "xkb_state_new")
    XKB_SYM(state_unref, "xkb_state_unref")
    XKB_SYM(state_update_mask, "xkb_state_update_mask")
    XKB_SYM(state_key_get_utf8, "xkb_state_key_get_utf8")
#undef XKB_SYM
    g_xkb.ctx = g_xkb.context_new(0);
    g_xkb.loaded = g_xkb.ctx != nullptr;
    return g_xkb.loaded;
}

void LoadKeymap(uint32_t format, int fd, uint32_t size)
{
    if (format != 1   || fd < 0 || size == 0 || !LoadXkb())
        return;
    
    void* m = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (m == MAP_FAILED)
        return;
    std::string text(static_cast<const char*>(m), strnlen(static_cast<const char*>(m), size));
    munmap(m, size);
    void* km = g_xkb.keymap_new_from_string(g_xkb.ctx, text.c_str(), 1, 0);
    if (!km)
        return;
    void* st = g_xkb.state_new(km);
    if (!st)
    {
        g_xkb.keymap_unref(km);
        return;
    }
    if (g_xkb.state)
        g_xkb.state_unref(g_xkb.state);
    if (g_xkb.keymap)
        g_xkb.keymap_unref(g_xkb.keymap);
    g_xkb.keymap = km;
    g_xkb.state = st;
}

uint32_t ModBit(uint32_t evdev)
{
    const char* name = nullptr;
    uint32_t fallback = 0;
    switch (evdev)
    {
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT:
        name = "Shift", fallback = 0;
        break;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:
        name = "Control", fallback = 2;
        break;
    case KEY_LEFTALT:
    case KEY_RIGHTALT:
        name = "Mod1", fallback = 3;
        break;
    case KEY_LEFTMETA:
    case KEY_RIGHTMETA:
        name = "Mod4", fallback = 6;
        break;
    default:
        return 0;
    }
    uint32_t idx = fallback;
    if (g_xkb.keymap)
    {
        const uint32_t i = g_xkb.keymap_mod_get_index(g_xkb.keymap, name);
        if (i < 32)
            idx = i;
    }
    return 1u << idx;
}

template <typename... A>
void Call(const Entry& e, size_t index, void* data, A... args)
{
    if (!e.impl)
        return;
    using Fn = void (*)(void*, void*, A...);
    auto fn = reinterpret_cast<Fn>(e.impl[index]);
    if (fn)
        fn(data, e.proxy, args...);
}

bool HasFrame(const Entry& e)
{
    return p_get_version && p_get_version(e.proxy) >= 5;
}

void ptr_enter(void* data, void* p, uint32_t serial, void* surface, int32_t sx, int32_t sy)
{
    Entry e;
    if (!Lookup(p, e))
        return;
    if (!e.decor)
    {
        NoteInputThread();
        g_lastSerial = serial;
        g_ptrSurface = surface;
        g_synthInside = false;
        g_ptrInside = true;
        g_x = FromFixed(sx);
        g_y = FromFixed(sy);
        if (!g_locked)
        {
            g_uiX = static_cast<float>(g_x) * UiScale(false);
            g_uiY = static_cast<float>(g_y) * UiScale(true);
        }
        PushUi({UiEvent::MouseMove, false, 0, 0, 0, g_uiX, g_uiY, {}});
    }
    Call(e, 0, data, serial, surface, sx, sy);
}

void ptr_leave(void* data, void* p, uint32_t serial, void* surface)
{
    Entry e;
    if (!Lookup(p, e))
        return;
    if (!e.decor)
    {
        g_lastSerial = serial;
        g_ptrInside = false;
        g_synthInside = false;
        PushUi({UiEvent::PointerLeave, false, 0, 0, 0, 0, 0, {}});
    }
    Call(e, 1, data, serial, surface);
}

void ptr_motion(void* data, void* p, uint32_t time, int32_t sx, int32_t sy)
{
    Entry e;
    if (!Lookup(p, e))
        return;
    if (!e.decor)
    {
        g_x = FromFixed(sx);
        g_y = FromFixed(sy);
        g_uiX = static_cast<float>(g_x) * UiScale(false);
        g_uiY = static_cast<float>(g_y) * UiScale(true);
        PushUi({UiEvent::MouseMove, false, 0, 0, 0, g_uiX, g_uiY, {}});
        if (g_capture)
            return;
    }
    Call(e, 2, data, time, sx, sy);
}

void ptr_button(void* data, void* p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state)
{
    Entry e;
    if (!Lookup(p, e))
        return;
    if (!e.decor)
    {
        g_lastSerial = serial;
        const int idx = ButtonIndex(button);
        const bool down = state == 1;
        if (idx >= 0)
            PushUi({UiEvent::MouseButton, down, static_cast<uint8_t>(idx), 0, 0, 0, 0, {}});
        if (idx >= 0)
        {
            const uint32_t bit = 1u << idx;
            if (down)
            {
                if (g_capture)
                    return;
                g_heldButtons |= bit;
            }
            else
            {
                if (!(g_heldButtons & bit))
                    return; 
                g_heldButtons &= ~bit;
            }
        }
        else if (g_capture && down)
            return;
    }
    Call(e, 3, data, serial, time, button, state);
}

void ptr_axis(void* data, void* p, uint32_t time, uint32_t axis, int32_t value)
{
    Entry e;
    if (!Lookup(p, e))
        return;
    if (!e.decor)
    {
        
        const float notches = static_cast<float>(-FromFixed(value) / 15.0);
        PushUi({UiEvent::Wheel, false, 0, 0, 0, axis == 1 ? notches : 0.f, axis == 0 ? notches : 0.f, {}});
        if (g_capture)
            return;
    }
    Call(e, 4, data, time, axis, value);
}

void ptr_frame(void* data, void* p)
{
    Entry e;
    if (Lookup(p, e))
        Call(e, 5, data);
}

void ptr_axis_source(void* data, void* p, uint32_t source)
{
    Entry e;
    if (!Lookup(p, e) || (!e.decor && g_capture))
        return;
    Call(e, 6, data, source);
}

void ptr_axis_stop(void* data, void* p, uint32_t time, uint32_t axis)
{
    Entry e;
    if (!Lookup(p, e) || (!e.decor && g_capture))
        return;
    Call(e, 7, data, time, axis);
}

void ptr_axis_discrete(void* data, void* p, uint32_t axis, int32_t discrete)
{
    Entry e;
    if (!Lookup(p, e) || (!e.decor && g_capture))
        return;
    Call(e, 8, data, axis, discrete);
}

void ptr_axis_value120(void* data, void* p, uint32_t axis, int32_t v)
{
    Entry e;
    if (!Lookup(p, e) || (!e.decor && g_capture))
        return;
    Call(e, 9, data, axis, v);
}

void ptr_axis_relative_direction(void* data, void* p, uint32_t axis, uint32_t dir)
{
    Entry e;
    if (!Lookup(p, e) || (!e.decor && g_capture))
        return;
    Call(e, 10, data, axis, dir);
}

void* const kPointerTable[] = {
    reinterpret_cast<void*>(&ptr_enter),          reinterpret_cast<void*>(&ptr_leave),
    reinterpret_cast<void*>(&ptr_motion),         reinterpret_cast<void*>(&ptr_button),
    reinterpret_cast<void*>(&ptr_axis),           reinterpret_cast<void*>(&ptr_frame),
    reinterpret_cast<void*>(&ptr_axis_source),    reinterpret_cast<void*>(&ptr_axis_stop),
    reinterpret_cast<void*>(&ptr_axis_discrete),  reinterpret_cast<void*>(&ptr_axis_value120),
    reinterpret_cast<void*>(&ptr_axis_relative_direction),
};

void kb_keymap(void* data, void* k, uint32_t format, int32_t fd, uint32_t size)
{
    Entry e;
    if (!Lookup(k, e))
        return;
    if (!e.decor)
        LoadKeymap(format, fd, size);
    Call(e, 0, data, format, fd, size);
}

void kb_enter(void* data, void* k, uint32_t serial, void* surface, void* keys)
{
    Entry e;
    if (!Lookup(k, e))
        return;
    if (!e.decor)
    {
        NoteInputThread();
        g_lastSerial = serial;
        g_kbSurface = surface;
        g_kbFocus = true;
        PushUi({UiEvent::Focus, true, 0, 0, 0, 0, 0, {}});
    }
    Call(e, 1, data, serial, surface, keys);
}

void kb_leave(void* data, void* k, uint32_t serial, void* surface)
{
    Entry e;
    if (!Lookup(k, e))
        return;
    if (!e.decor)
    {
        g_lastSerial = serial;
        g_kbFocus = false;
        g_keyDown.reset(); 
        g_injMods = 0;
        PushUi({UiEvent::Focus, false, 0, 0, 0, 0, 0, {}});
    }
    Call(e, 2, data, serial, surface);
}

void kb_key(void* data, void* k, uint32_t serial, uint32_t time, uint32_t key, uint32_t state)
{
    Entry e;
    if (!Lookup(k, e))
        return;
    if (e.decor)
    {
        Call(e, 3, data, serial, time, key, state);
        return;
    }
    NoteInputThread();
    g_lastSerial = serial;
    const bool down = state != 0; 
    const bool repeat = state == 2;
    if (key < g_keyDown.size())
    {
        if (!down && g_swallowed[key])
        {
            g_swallowed[key] = false;
            return;
        }
        const uint32_t vk = keymap::evdev_to_vk(key);
        if (!repeat)
            if (KeyFilter f = g_filter.load())
                if (f(vk, key, down))
                {
                    if (down)
                        g_swallowed[key] = true;
                    return;
                }
        UiEvent ev{UiEvent::Key, down, 0, vk, key, 0, 0, {}};
        PushUi(ev);
        if (down && g_xkb.state)
        {
            char buf[8] = {};
            const int n = g_xkb.state_key_get_utf8(g_xkb.state, key + 8, buf, sizeof(buf));
            if (n > 0 && n < 8 && static_cast<unsigned char>(buf[0]) >= 0x20 && buf[0] != 0x7F)
            {
                UiEvent t{UiEvent::Text, true, 0, 0, 0, 0, 0, {}};
                std::memcpy(t.text, buf, static_cast<size_t>(n));
                PushUi(t);
            }
        }
        if (down)
        {
            if (g_capture && (vk == 0 || vk != g_passVk.load()))
                return;
            g_keyDown[key] = true;
        }
        else
        {
            if (!g_keyDown[key])
                return;
            g_keyDown[key] = false;
        }
    }
    Call(e, 3, data, serial, time, key, state);
}

void kb_modifiers(void* data, void* k, uint32_t serial, uint32_t dep, uint32_t latched, uint32_t locked,
                  uint32_t group)
{
    Entry e;
    if (!Lookup(k, e))
        return;
    if (!e.decor)
    {
        g_lastSerial = serial;
        g_realDep = dep, g_realLatched = latched, g_realLocked = locked, g_realGroup = group;
        if (g_xkb.state)
            g_xkb.state_update_mask(g_xkb.state, dep, latched, locked, 0, 0, group);
        dep |= g_injMods;
    }
    Call(e, 4, data, serial, dep, latched, locked, group);
}

void kb_repeat_info(void* data, void* k, int32_t rate, int32_t delay)
{
    Entry e;
    if (Lookup(k, e))
        Call(e, 5, data, rate, delay);
}

void* const kKeyboardTable[] = {
    reinterpret_cast<void*>(&kb_keymap), reinterpret_cast<void*>(&kb_enter),     reinterpret_cast<void*>(&kb_leave),
    reinterpret_cast<void*>(&kb_key),    reinterpret_cast<void*>(&kb_modifiers), reinterpret_cast<void*>(&kb_repeat_info),
};

void rel_motion(void* data, void* r, uint32_t hi, uint32_t lo, int32_t dx, int32_t dy, int32_t dxu, int32_t dyu)
{
    Entry e;
    if (!Lookup(r, e))
        return;
    if (!e.decor && g_locked)
    {
        
        float x = g_uiX + static_cast<float>(FromFixed(dx)) * UiScale(false);
        float y = g_uiY + static_cast<float>(FromFixed(dy)) * UiScale(true);
        const float w = g_boundW, h = g_boundH;
        x = std::fmax(0.f, w > 0 ? std::fmin(x, w - 1) : x);
        y = std::fmax(0.f, h > 0 ? std::fmin(y, h - 1) : y);
        g_uiX = x, g_uiY = y;
        PushUi({UiEvent::MouseMove, false, 0, 0, 0, x, y, {}});
    }
    if (!e.decor && g_capture)
        return;
    Call(e, 0, data, hi, lo, dx, dy, dxu, dyu);
}

void* const kRelativeTable[] = {reinterpret_cast<void*>(&rel_motion)};

void lock_locked(void* data, void* l)
{
    Entry e;
    if (!Lookup(l, e))
        return;
    if (!e.decor)
        g_locked = true;
    Call(e, 0, data);
}

void lock_unlocked(void* data, void* l)
{
    Entry e;
    if (!Lookup(l, e))
        return;
    if (!e.decor)
        g_locked = false;
    Call(e, 1, data);
}

void* const kLockedTable[] = {reinterpret_cast<void*>(&lock_locked), reinterpret_cast<void*>(&lock_unlocked)};

struct Op
{
    enum Type : uint8_t
    {
        MoveAbs,
        MoveRel,
        Button,
        Wheel,
        Key,
        Focus,
        ReleaseAll
    } type;
    double a = 0, b = 0;
    uint32_t u = 0;
    bool down = false;
};

std::mutex g_opMu;
std::deque<Op> g_ops;

void PushOp(const Op& op)
{
    std::lock_guard<std::mutex> lock(g_opMu);
    if (g_ops.size() < 4096)
        g_ops.push_back(op);
}

void* GameSurface()
{
    return g_ptrSurface ? g_ptrSurface : g_kbSurface;
}

bool EnsurePointerInside(const Entry& p, void* data)
{
    if (g_ptrInside)
        return true;
    void* surface = GameSurface();
    if (!surface)
        return false;
    Call(p, 0, data, g_lastSerial.load(), surface, ToFixed(g_x), ToFixed(g_y));
    g_ptrInside = true;
    g_synthInside = true;
    return true;
}

void SendMods(const Entry& k, void* data)
{
    Call(k, 4, data, g_lastSerial.load(), g_realDep | g_injMods, g_realLatched, g_realLocked, g_realGroup);
}

void RunOp(const Op& op)
{
    Entry p{}, k{}, r{};
    const bool havePtr = GameEntry(Kind::Pointer, p);
    const bool haveKb = GameEntry(Kind::Keyboard, k);
    const bool haveRel = GameEntry(Kind::Relative, r);
    void* pdata = havePtr ? p_get_user_data(p.proxy) : nullptr;
    void* kdata = haveKb ? p_get_user_data(k.proxy) : nullptr;
    const uint32_t t = NowMs();

    switch (op.type)
    {
    case Op::MoveAbs:
    {
        if (!havePtr || !EnsurePointerInside(p, pdata))
            return;
        double x = op.a, y = op.b;
        const float w = g_boundW, h = g_boundH;
        if (w > 0 && h > 0)
        {
            x = std::fmin(std::fmax(x, 0.0), w - 1.0);
            y = std::fmin(std::fmax(y, 0.0), h - 1.0);
        }
        g_x = x, g_y = y;
        Call(p, 2, pdata, t, ToFixed(x), ToFixed(y));
        if (HasFrame(p))
            Call(p, 5, pdata);
        return;
    }
    case Op::MoveRel:
        if (g_locked && haveRel)
        {
            const uint64_t us = NowUs();
            void* rdata = p_get_user_data(r.proxy);
            Call(r, 0, rdata, static_cast<uint32_t>(us >> 32), static_cast<uint32_t>(us), ToFixed(op.a),
                 ToFixed(op.b), ToFixed(op.a), ToFixed(op.b));
            if (havePtr && HasFrame(p))
                Call(p, 5, pdata);
            return;
        }
        RunOp({Op::MoveAbs, g_x + op.a, g_y + op.b, 0, false});
        return;
    case Op::Button:
    {
        if (!havePtr || op.u > 4 || !EnsurePointerInside(p, pdata))
            return;
        const uint32_t bit = 1u << op.u;
        if (op.down)
            g_heldButtons |= bit;
        else
            g_heldButtons &= ~bit;
        Call(p, 3, pdata, g_lastSerial.load(), t, static_cast<uint32_t>(BTN_LEFT + op.u), op.down ? 1u : 0u);
        if (HasFrame(p))
            Call(p, 5, pdata);
        return;
    }
    case Op::Wheel:
    {
        if (!havePtr || !EnsurePointerInside(p, pdata))
            return;
        const uint32_t v = p_get_version(p.proxy);
        const double n = -op.a; 
        if (v >= 5)
            Call(p, 6, pdata, 0u  );
        if (v >= 8)
            Call(p, 9, pdata, 0u, static_cast<int32_t>(std::lround(n * 120.0)));
        else if (v >= 5)
            Call(p, 8, pdata, 0u, static_cast<int32_t>(std::lround(n)));
        Call(p, 4, pdata, t, 0u, ToFixed(n * 15.0));
        if (v >= 5)
            Call(p, 5, pdata);
        return;
    }
    case Op::Key:
    {
        if (!haveKb || !g_kbFocus || op.u >= g_keyDown.size())
            return;
        if (const uint32_t mod = ModBit(op.u))
        {
            if (op.down)
                g_injMods |= mod;
            else
                g_injMods &= ~mod;
        }
        g_keyDown[op.u] = op.down;
        Call(k, 3, kdata, g_lastSerial.load(), t, op.u, op.down ? 1u : 0u);
        if (ModBit(op.u))
            SendMods(k, kdata);
        return;
    }
    case Op::Focus:
    {
        if (!haveKb || !g_kbSurface)
            return;
        if (op.down && !g_kbFocus)
        {
            struct WlArray
            {
                size_t size, alloc;
                void* data;
            } empty{0, 0, nullptr};
            Call(k, 1, kdata, g_lastSerial.load(), g_kbSurface, static_cast<void*>(&empty));
            SendMods(k, kdata);
            g_kbFocus = true;
        }
        else if (!op.down && g_kbFocus)
        {
            Call(k, 2, kdata, g_lastSerial.load(), g_kbSurface);
            g_kbFocus = false;
            g_keyDown.reset();
        }
        return;
    }
    case Op::ReleaseAll:
    {
        if (haveKb && g_kbFocus)
        {
            bool mods = false;
            for (uint32_t key = 0; key < g_keyDown.size(); ++key)
                if (g_keyDown[key])
                {
                    Call(k, 3, kdata, g_lastSerial.load(), t, key, 0u);
                    mods |= ModBit(key) != 0;
                    g_keyDown[key] = false;
                }
            if (g_injMods || mods)
            {
                g_injMods = 0;
                SendMods(k, kdata);
            }
        }
        g_keyDown.reset();
        if (havePtr && g_heldButtons)
        {
            for (uint32_t b = 0; b < 5; ++b)
                if (g_heldButtons & (1u << b))
                    Call(p, 3, pdata, g_lastSerial.load(), t, static_cast<uint32_t>(BTN_LEFT + b), 0u);
            if (HasFrame(p))
                Call(p, 5, pdata);
        }
        g_heldButtons = 0;
        return;
    }
    }
}

thread_local int t_dispatchDepth = 0;

void Drain()
{
    if (!g_haveInputThread.load(std::memory_order_acquire) || !pthread_equal(g_inputThread, pthread_self()))
        return;
    std::deque<Op> ops;
    {
        std::lock_guard<std::mutex> lock(g_opMu);
        ops.swap(g_ops);
    }
    for (const Op& op : ops)
        RunOp(op);
}

Kind Classify(const char* cls)
{
    if (!cls)
        return Kind::None;
    if (!std::strcmp(cls, "wl_pointer"))
        return Kind::Pointer;
    if (!std::strcmp(cls, "wl_keyboard"))
        return Kind::Keyboard;
    if (!std::strcmp(cls, "zwp_relative_pointer_v1"))
        return Kind::Relative;
    if (!std::strcmp(cls, "zwp_locked_pointer_v1"))
        return Kind::Locked;
    return Kind::None;
}

std::mutex g_tlMu;
std::vector<std::pair<void*, void* const*>> g_tlImpl; 

void* const* TopLevelImpl(void* tl)
{
    std::lock_guard<std::mutex> lock(g_tlMu);
    for (auto& [p, impl] : g_tlImpl)
        if (p == tl)
            return impl;
    return nullptr;
}
void tl_configure(void* data, void* tl, int32_t w, int32_t h, void* states)
{
    if (w > 0 && h > 0 && w < 65536 && h < 65536)
        g_logicalW = w, g_logicalH = h;
    if (void* const* impl = TopLevelImpl(tl))
        if (impl[0])
            reinterpret_cast<void (*)(void*, void*, int32_t, int32_t, void*)>(impl[0])(data, tl, w, h, states);
}
void tl_close(void* data, void* tl)
{
    if (void* const* impl = TopLevelImpl(tl))
        if (impl[1])
            reinterpret_cast<void (*)(void*, void*)>(impl[1])(data, tl);
}
void tl_configure_bounds(void* data, void* tl, int32_t w, int32_t h)
{
    if (void* const* impl = TopLevelImpl(tl))
        if (impl[2])
            reinterpret_cast<void (*)(void*, void*, int32_t, int32_t)>(impl[2])(data, tl, w, h);
}
void tl_wm_capabilities(void* data, void* tl, void* caps)
{
    if (void* const* impl = TopLevelImpl(tl))
        if (impl[3])
            reinterpret_cast<void (*)(void*, void*, void*)>(impl[3])(data, tl, caps);
}
void* const kTopLevelTable[] = {reinterpret_cast<void*>(&tl_configure), reinterpret_cast<void*>(&tl_close),
                                reinterpret_cast<void*>(&tl_configure_bounds),
                                reinterpret_cast<void*>(&tl_wm_capabilities)};

int d_add_listener(void* proxy, Impl impl, void* data)
{
    if (proxy && impl)
        if (const char* cls = p_get_class(proxy))
        {
            if (!std::strcmp(cls, "wl_seat"))
                g_seat.store(proxy);
            else if (!std::strcmp(cls, "xdg_toplevel") && (++g_tlSeen, g_tlVersion = static_cast<int>(p_get_version(proxy)),
                                                           p_get_version(proxy) <= 7))
            {
                
                
                ++g_tlTapped;
                {
                    std::lock_guard<std::mutex> lock(g_tlMu);
                    std::erase_if(g_tlImpl, [&](const auto& e) { return e.first == proxy; });
                    g_tlImpl.emplace_back(proxy, reinterpret_cast<void* const*>(impl));
                }
                return o_add_listener(proxy, reinterpret_cast<Impl>(const_cast<void**>(kTopLevelTable)), data);
            }
            else if (void* const* tap = wl_clipboard::tap_listener(proxy, cls, reinterpret_cast<void* const*>(impl)))
                return o_add_listener(proxy, reinterpret_cast<Impl>(const_cast<void**>(tap)), data);
        }
    const Kind kind = proxy && impl ? Classify(p_get_class(proxy)) : Kind::None;
    if (kind == Kind::None)
        return o_add_listener(proxy, impl, data);

    bool decor = false;
    Dl_info info{};
    if (dladdr(__builtin_return_address(0), &info) && info.dli_fname)
        decor = std::strstr(info.dli_fname, "libdecor") != nullptr;

    {
        std::lock_guard<std::mutex> lock(g_regMu);
        for (auto it = g_entries.begin(); it != g_entries.end(); ++it)
            if (it->proxy == proxy)
            {
                g_entries.erase(it);
                break;
            }
        g_entries.push_back({proxy, impl, kind, decor});
    }
    if (!decor && (kind == Kind::Pointer || kind == Kind::Keyboard) && !g_haveInputThread)
        NoteInputThread();

    void* const* table = kind == Kind::Pointer    ? kPointerTable
                         : kind == Kind::Keyboard ? kKeyboardTable
                         : kind == Kind::Relative ? kRelativeTable
                                                  : kLockedTable;
    const int r = o_add_listener(proxy, reinterpret_cast<Impl>(const_cast<void**>(table)), data);
    if (r != 0)
    {
        std::lock_guard<std::mutex> lock(g_regMu);
        for (auto it = g_entries.begin(); it != g_entries.end(); ++it)
            if (it->proxy == proxy)
            {
                g_entries.erase(it);
                break;
            }
    }
    return r;
}

void d_proxy_destroy(void* proxy)
{
    if (proxy)
    {
        wl_clipboard::on_proxy_destroy(proxy);
        std::lock_guard<std::mutex> lock(g_tlMu);
        std::erase_if(g_tlImpl, [&](const auto& e) { return e.first == proxy; });
    }
    if (proxy)
    {
        std::lock_guard<std::mutex> lock(g_regMu);
        for (auto it = g_entries.begin(); it != g_entries.end(); ++it)
            if (it->proxy == proxy)
            {
                if (it->kind == Kind::Locked && !it->decor)
                    g_locked = false;
                g_entries.erase(it);
                break;
            }
    }
    
    if (proxy == g_ptrSurface)
        g_ptrSurface = nullptr, g_ptrInside = false;
    if (proxy == g_kbSurface)
        g_kbSurface = nullptr, g_kbFocus = false;
    o_proxy_destroy(proxy);
}

int d_dispatch_pending(void* display, void* queue)
{
    g_display.store(display, std::memory_order_relaxed);
    ++t_dispatchDepth;
    const int r = o_dispatch_pending(display, queue);
    if (--t_dispatchDepth == 0)
        Drain();
    return r;
}

int d_dispatch_timeout(void* display, void* queue, const timespec* timeout)
{
    g_display.store(display, std::memory_order_relaxed);
    ++t_dispatchDepth;
    const int r = o_dispatch_timeout(display, queue, timeout);
    if (--t_dispatchDepth == 0)
        Drain();
    return r;
}

int d_dispatch_queue(void* display, void* queue)
{
    ++t_dispatchDepth;
    const int r = o_dispatch_queue(display, queue);
    if (--t_dispatchDepth == 0)
        Drain();
    return r;
}

void OnWaylandLoaded(const link_map* map, void*)
{
    if (g_hooked)
        return;
    auto sym = [map](const char* n) { return dl_watch::find_symbol(map, n); };
    void* addListener = sym("wl_proxy_add_listener");
    void* destroy = sym("wl_proxy_destroy");
    void* pending = sym("wl_display_dispatch_queue_pending");
    void* timeout = sym("wl_display_dispatch_queue_timeout");
    void* queue = timeout ? nullptr : sym("wl_display_dispatch_queue");
    p_get_class = reinterpret_cast<decltype(p_get_class)>(sym("wl_proxy_get_class"));
    p_get_version = reinterpret_cast<decltype(p_get_version)>(sym("wl_proxy_get_version"));
    p_get_user_data = reinterpret_cast<decltype(p_get_user_data)>(sym("wl_proxy_get_user_data"));
    if (!addListener || !destroy || !pending || !(timeout || queue) || !p_get_class || !p_get_version ||
        !p_get_user_data)
    {
        g_hookError = std::string("libwayland-client exports missing in ") + (map->l_name ? map->l_name : "?");
        return;
    }

    struct Step
    {
        void* target;
        void* detour;
        void** orig;
    } steps[] = {
        {pending, reinterpret_cast<void*>(&d_dispatch_pending), reinterpret_cast<void**>(&o_dispatch_pending)},
        {timeout ? timeout : queue,
         timeout ? reinterpret_cast<void*>(&d_dispatch_timeout) : reinterpret_cast<void*>(&d_dispatch_queue),
         timeout ? reinterpret_cast<void**>(&o_dispatch_timeout) : reinterpret_cast<void**>(&o_dispatch_queue)},
        {destroy, reinterpret_cast<void*>(&d_proxy_destroy), reinterpret_cast<void**>(&o_proxy_destroy)},
        
        {addListener, reinterpret_cast<void*>(&d_add_listener), reinterpret_cast<void**>(&o_add_listener)},
    };
    size_t done = 0;
    for (; done < sizeof(steps) / sizeof(steps[0]); ++done)
    {
        std::string err;
        if (!hook::install(steps[done].target, steps[done].detour, steps[done].orig, &err))
        {
            g_hookError = "hook " + std::to_string(done) + " failed: " + err;
            break;
        }
    }
    if (done != sizeof(steps) / sizeof(steps[0]))
    {
        while (done-- > 0)
            hook::remove(steps[done].target); 
        return;
    }
    g_hookError.clear();
    g_hooked = true;
}
} 

bool init(std::string* error)
{
    static std::once_flag once;
    static bool ok = false;
    static std::string err;
    std::call_once(once,
                   []
                   {
                       
                       
                       
                       
                       if (void* h = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL))
                       {
                           void* any = dlsym(h, "wl_proxy_add_listener");
                           Dl_info info{};
                           link_map* map = nullptr;
                           if (any && dladdr1(any, &info, reinterpret_cast<void**>(&map), RTLD_DL_LINKMAP) && map)
                           {
                               OnWaylandLoaded(map, nullptr);
                               ok = g_hooked;
                               if (!ok)
                                   err = g_hookError;
                               return; 
                           }
                           err = "libwayland-client loaded but wl_proxy_add_listener not resolvable";
                       }
                       ok = dl_watch::watch("libwayland-client.so", &OnWaylandLoaded, nullptr, &err);
                   });
    if (!ok && error)
        *error = err;
    else if (ok && !g_hookError.empty() && error)
        *error = g_hookError;
    return ok && g_hookError.empty();
}

Connection connection()
{
    Connection c;
    c.display = g_display.load();
    c.seat = g_seat.load();
    c.serial = g_lastSerial.load();
    return c;
}

Status status()
{
    Status s{};
    s.hooked = g_hooked;
    Entry e;
    s.pointerBound = GameEntry(Kind::Pointer, e);
    s.keyboardBound = GameEntry(Kind::Keyboard, e);
    s.relativeBound = GameEntry(Kind::Relative, e);
    s.keyboardFocus = g_kbFocus && (g_focusHoldCount.load(std::memory_order_acquire) == 0);
    s.pointerInside = g_ptrInside;
    s.pointerLocked = g_locked;
    s.x = g_x;
    s.y = g_y;
    s.heldButtons = g_heldButtons;
    s.width = g_boundW;
    s.height = g_boundH;
    return s;
}

void set_capture(bool on)
{
    const bool was = g_capture.exchange(on);
    if (on && !was)
        PushOp({Op::ReleaseAll, 0, 0, 0, false});
}

bool capture()
{
    return g_capture;
}

void set_capture_passthrough_vk(uint32_t vk)
{
    g_passVk = vk;
}

void set_key_filter(KeyFilter filter)
{
    g_filter = filter;
}

bool poll_ui_event(UiEvent& out)
{
    std::lock_guard<std::mutex> lock(g_uiMu);
    if (g_ui.empty())
        return false;
    out = g_ui.front();
    g_ui.pop_front();
    return true;
}

void inject_mouse_move_abs(double x, double y)
{
    if (std::isfinite(x) && std::isfinite(y))
        PushOp({Op::MoveAbs, x, y, 0, false});
}

void inject_mouse_move_rel(double dx, double dy)
{
    if (std::isfinite(dx) && std::isfinite(dy))
        PushOp({Op::MoveRel, dx, dy, 0, false});
}

void inject_mouse_button(int button, bool down)
{
    if (button >= 0 && button <= 4)
        PushOp({Op::Button, 0, 0, static_cast<uint32_t>(button), down});
}

void inject_wheel(double notches)
{
    if (std::isfinite(notches) && notches != 0)
        PushOp({Op::Wheel, notches, 0, 0, false});
}

void inject_key_vk(uint32_t vk, bool down)
{
    if (const uint32_t ev = keymap::vk_to_evdev(vk))
        PushOp({Op::Key, 0, 0, ev, down});
}

void inject_focus(bool focused)
{
    PushOp({Op::Focus, 0, 0, 0, focused});
}

void push_focus_hold()
{
    if (g_focusHoldCount.fetch_add(1, std::memory_order_acq_rel) == 0)
        inject_focus(false);
}

void pop_focus_hold()
{
    int cur = g_focusHoldCount.load(std::memory_order_acquire);
    while (cur > 0)
    {
        if (g_focusHoldCount.compare_exchange_weak(cur, cur - 1, std::memory_order_acq_rel))
        {
            if (cur == 1)
                inject_focus(true);
            return;
        }
    }
}

void set_ui_bounds(float width, float height)
{
    if (std::isfinite(width) && std::isfinite(height) && width >= 0 && height >= 0)
    {
        g_boundW = width;
        g_boundH = height;
    }
}

std::string describe()
{
    const Status s = status();
    char b[512];
    std::snprintf(b, sizeof(b),
                  "hooked=%d err='%s' pointer=%d keyboard=%d relative=%d focus=%d inside=%d locked=%d pos=(%.1f,%.1f) "
                  "buttons=0x%x capture=%d xkb=%d logical=%dx%d uiscale=%.3f toplevel seen=%d v%d tapped=%d",
                  s.hooked, g_hookError.c_str(), s.pointerBound, s.keyboardBound, s.relativeBound, s.keyboardFocus,
                  s.pointerInside, s.pointerLocked, s.x, s.y, s.heldButtons, g_capture.load(), g_xkb.state != nullptr,
                  g_logicalW.load(), g_logicalH.load(), UiScale(false), g_tlSeen.load(), g_tlVersion.load(),
                  g_tlTapped.load());
    return b;
}
} 

#ifdef SOBER_WL_INPUT_TESTING
namespace sober::port::wl_input
{

void testing_seed_surface(void* surface)
{
    g_kbSurface = surface;
}
} 
#endif
