#include "client/env/libs/input/Input.hpp"

#include "client/env/env.hpp"
#include "client/env/libs/http/http.hpp"

#include "core/diagnostics/log.hpp"
#include "port/clipboard.hpp"
#include "port/notify.hpp"
#include "port/paths.hpp"
#include "port/wl_input.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

namespace
{
namespace wl = ::sober::port::wl_input;

constexpr int kMbOk = 0, kMbOkCancel = 1, kMbAbortRetryIgnore = 2, kMbYesNoCancel = 3, kMbYesNo = 4,
              kMbRetryCancel = 5;
constexpr int kIdOk = 1, kIdRetry = 4, kIdYes = 6;

bool EnsureHub()
{
    std::string err;
    if (wl::init(&err))
        return true;
    static bool logged = false;
    if (!logged)
    {
        logged = true;
        LOGF("input", "wayland input hub unavailable: %s", err.c_str());
    }
    return false;
}

void EnsureKeyboardFocus()
{
    if (!wl::status().keyboardFocus)
        wl::inject_focus(true);
}

void Key(int vk, bool down)
{
    if (!EnsureHub())
        return;
    EnsureKeyboardFocus();
    wl::inject_key_vk(static_cast<uint32_t>(vk), down);
}

void Button(int button, bool down)
{
    if (EnsureHub())
        wl::inject_mouse_button(button, down);
}

} 

int Input::setclipboard(lua_State* L)
{
    if (!lua_isstring(L, 1))
        return 0;
    size_t len = 0;
    const char* text = lua_tolstring(L, 1, &len);
    if (text)
        ::sober::port::clipboard_set(std::string(text, len));
    return 0;
}

int Input::getclipboard(lua_State* L)
{
    const std::string value = ::sober::port::clipboard_get();
    lua_pushlstring(L, value.data(), value.size());
    return 1;
}

int Input::messagebox(lua_State* L)
{
    const char* text = luaL_checkstring(L, 1);
    const char* caption = luaL_checkstring(L, 2);
    const int flags = static_cast<int>(luaL_optinteger(L, 3, kMbOk));

    
    ::sober::port::notify_async(caption ? caption : "", text ? text : "");

    int result = kIdOk;
    switch (flags & 0xF)
    {
    case kMbYesNo:
    case kMbYesNoCancel:
        result = kIdYes;
        break;
    case kMbRetryCancel:
    case kMbAbortRetryIgnore:
        result = kIdRetry;
        break;
    case kMbOkCancel:
    default:
        result = kIdOk;
        break;
    }
    lua_pushinteger(L, result);
    return 1;
}

int Input::isrbxactive(lua_State* L)
{
    lua_pushboolean(L, EnsureHub() && wl::status().keyboardFocus ? 1 : 0);
    return 1;
}

int Input::iswindowactive(lua_State* L)
{
    lua_pushboolean(L, EnsureHub() && wl::status().keyboardFocus ? 1 : 0);
    return 1;
}

int Input::keypress(lua_State* L)
{
    const int key = static_cast<int>(luaL_checkinteger(L, 1));
    if (key < 0 || key > 255)
        return 0;
    Key(key, true);
    return 0;
}

int Input::keyrelease(lua_State* L)
{
    const int key = static_cast<int>(luaL_checkinteger(L, 1));
    if (key < 0 || key > 255)
        return 0;
    Key(key, false);
    return 0;
}

int Input::mouse1click(lua_State* L)
{
    Button(0, true);
    Button(0, false);
    return 0;
}

int Input::mouse1press(lua_State* L)
{
    Button(0, true);
    return 0;
}

int Input::mouse1release(lua_State* L)
{
    Button(0, false);
    return 0;
}

int Input::mouse2click(lua_State* L)
{
    Button(1, true);
    Button(1, false);
    return 0;
}

int Input::mouse2press(lua_State* L)
{
    Button(1, true);
    return 0;
}

int Input::mouse2release(lua_State* L)
{
    Button(1, false);
    return 0;
}

int Input::mousemoverel(lua_State* L)
{
    const double x = static_cast<double>(luaL_checkinteger(L, 1));
    const double y = static_cast<double>(luaL_checkinteger(L, 2));
    
    if (EnsureHub())
        wl::inject_mouse_move_rel(x, y);
    return 0;
}

int Input::mousemoveabs(lua_State* L)
{
    const double x = static_cast<double>(luaL_checkinteger(L, 1));
    const double y = static_cast<double>(luaL_checkinteger(L, 2));
    if (EnsureHub())
        wl::inject_mouse_move_abs(x, y);
    return 0;
}

int Input::inputdiag(lua_State* L)
{
    const bool hub = EnsureHub();
    const wl::Status s = wl::status();

    lua_newtable(L);
    lua_pushboolean(L, hub && (s.pointerBound || s.keyboardBound));
    lua_setfield(L, -2, "found");
    lua_pushboolean(L, s.keyboardFocus);
    lua_setfield(L, -2, "foreground");
    lua_pushstring(L, s.keyboardFocus ? "Roblox" : "");
    lua_setfield(L, -2, "fg_title");
    lua_pushinteger(L, static_cast<lua_Integer>(s.width));
    lua_setfield(L, -2, "client_w");
    lua_pushinteger(L, static_cast<lua_Integer>(s.height));
    lua_setfield(L, -2, "client_h");
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "origin_x");
    lua_pushinteger(L, 0);
    lua_setfield(L, -2, "origin_y");
    lua_pushinteger(L, static_cast<lua_Integer>(s.x));
    lua_setfield(L, -2, "cursor_x");
    lua_pushinteger(L, static_cast<lua_Integer>(s.y));
    lua_setfield(L, -2, "cursor_y");
    lua_pushboolean(L, s.pointerLocked);
    lua_setfield(L, -2, "pointer_locked");
    const std::string d = wl::describe();
    lua_pushlstring(L, d.data(), d.size());
    lua_setfield(L, -2, "wayland");
    return 1;
}

int Input::inputsinject(lua_State* L)
{
    if (!EnsureHub() || !wl::status().keyboardBound)
        return 0;
    wl::inject_focus(true);
    lua_pushboolean(L, 1);
    return 1;
}

int Input::mousescroll(lua_State* L)
{
    const int delta = static_cast<int>(luaL_checkinteger(L, 1));
    if (EnsureHub() && delta != 0)
        wl::inject_wheel(static_cast<double>(delta));
    return 0;
}

int Input::keyclick(lua_State* L)
{
    const int key = static_cast<int>(luaL_checkinteger(L, 1));
    if (key < 0 || key > 255)
        return 0;
    Key(key, true);
    Key(key, false);
    return 0;
}

inline int Input::gethwid(lua_State* L)
{
    const std::string hwid = module::core::environment::c_http::get_hwid();
    lua_pushlstring(L, hwid.data(), hwid.size());
    return 1;
}

void Input::register_lib(lua_State* L)
{
    if (!L)
        return;

    EnsureHub();

    Environment->make_global(L, ("setclipboard"), Input::setclipboard, Input::funcnameinc++);
    Environment->make_global(L, ("setrbxclipboard"), Input::setclipboard, Input::funcnameinc++);
    Environment->make_global(L, ("getclipboard"), Input::getclipboard, Input::funcnameinc++);
    Environment->make_global(L, ("toclipboard"), Input::setclipboard, Input::funcnameinc++);

    Environment->make_global(L, ("messagebox"), Input::messagebox, Input::funcnameinc++);
    Environment->make_global(L, ("gethwid"), Input::gethwid, Input::funcnameinc++);
    Environment->make_global(L, ("isrbxactive"), Input::isrbxactive, Input::funcnameinc++);
    Environment->make_global(L, ("isgameactive"), Input::isrbxactive, Input::funcnameinc++);
    Environment->make_global(L, ("iswindowactive"), Input::iswindowactive, Input::funcnameinc++);

    Environment->make_global(L, ("keypress"), Input::keypress, Input::funcnameinc++);
    Environment->make_global(L, ("keyclick"), Input::keyclick, Input::funcnameinc++);
    Environment->make_global(L, ("keytap"), Input::keyclick, Input::funcnameinc++);
    Environment->make_global(L, ("keyrelease"), Input::keyrelease, Input::funcnameinc++);

    Environment->make_global(L, ("mouse1click"), Input::mouse1click, Input::funcnameinc++);
    Environment->make_global(L, ("mouse1press"), Input::mouse1press, Input::funcnameinc++);
    Environment->make_global(L, ("mouse1release"), Input::mouse1release, Input::funcnameinc++);
    Environment->make_global(L, ("mouse2click"), Input::mouse2click, Input::funcnameinc++);
    Environment->make_global(L, ("mouse2press"), Input::mouse2press, Input::funcnameinc++);
    Environment->make_global(L, ("mouse2release"), Input::mouse2release, Input::funcnameinc++);
    Environment->make_global(L, ("mousemoverel"), Input::mousemoverel, Input::funcnameinc++);
    Environment->make_global(L, ("mousemoveabs"), Input::mousemoveabs, Input::funcnameinc++);
    Environment->make_global(L, ("__inputdiag"), Input::inputdiag, Input::funcnameinc++);
    Environment->make_global(L, ("__inputsinject"), Input::inputsinject, Input::funcnameinc++);
    Environment->make_global(
        L, ("__client_focused"),
        +[](lua_State* L) -> int
        {
            
            lua_pushboolean(L, EnsureHub() && wl::status().keyboardFocus);
            return 1;
        },
        Input::funcnameinc++);

    
    
    
    Environment->make_global(
        L, ("__wheel_os"),
        +[](lua_State* L) -> int
        {
            const int delta = static_cast<int>(luaL_checkinteger(L, 1));
            const bool ok = EnsureHub() && wl::status().pointerBound && delta != 0;
            if (ok)
                wl::inject_wheel(static_cast<double>(delta));
            lua_pushboolean(L, ok);
            return 1;
        },
        Input::funcnameinc++);

    Environment->make_global(
        L, ("__wheel_os_cycle"),
        +[](lua_State* L) -> int
        {
            const int delta = static_cast<int>(luaL_checkinteger(L, 1));
            const bool ok = EnsureHub() && wl::status().pointerBound && delta != 0;
            if (ok)
            {
                wl::inject_wheel(static_cast<double>(delta));
                
                std::this_thread::sleep_for(std::chrono::milliseconds(90));
            }
            lua_pushboolean(L, ok);
            return 1;
        },
        Input::funcnameinc++);

    Environment->make_global(
        L, ("__focus_client"),
        +[](lua_State* L) -> int
        {
            
            const bool ok = EnsureHub() && wl::status().keyboardBound;
            if (ok)
                wl::inject_focus(true);
            lua_pushboolean(L, ok);
            return 1;
        },
        Input::funcnameinc++);
    Environment->make_global(L, ("mousescroll"), Input::mousescroll, Input::funcnameinc++);
}
