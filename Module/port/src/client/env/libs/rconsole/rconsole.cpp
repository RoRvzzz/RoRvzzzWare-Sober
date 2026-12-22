#include "client/env/libs/rconsole/rconsole.hpp"

#include "client/env/env.hpp"
#include "core/globals.hpp"

#include "port/paths.hpp"
#include "port/wl_input.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <functional>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

namespace RConsole
{
static std::mutex ConsoleMutex;
static std::queue<std::function<void()>> PendingOps;
static bool ConsoleFocusHeld = false;

static void SetConsoleFocusHeld(bool held)
{
    if (held == ConsoleFocusHeld)
        return;
    ConsoleFocusHeld = held;
    if (held)
        sober::port::wl_input::push_focus_hold();
    else
        sober::port::wl_input::pop_focus_hold();
}

static const struct
{
    const char* name;
    const char* ansi;
} ColorTokens[] = {{"@@RESET@@", "\x1b[0m"},
                   {"@@RED@@", "\x1b[31m"},
                   {"@@GREEN@@", "\x1b[32m"},
                   {"@@BLUE@@", "\x1b[34m"},
                   {"@@WHITE@@", "\x1b[37m"},
                   {"@@BLACK@@", "\x1b[30m"},
                   {"@@YELLOW@@", "\x1b[33m"},
                   {"@@CYAN@@", "\x1b[36m"},
                   {"@@MAGENTA@@", "\x1b[35m"},
                   {"@@GRAY@@", "\x1b[90m"},
                   {"@@BROWN@@", "\x1b[38;5;130m"},
                   {"@@ORANGE@@", "\x1b[38;5;208m"},
                   {"@@LIGHT_BLUE@@", "\x1b[94m"},
                   {"@@LIGHT_GREEN@@", "\x1b[92m"},
                   {"@@LIGHT_CYAN@@", "\x1b[96m"},
                   {"@@LIGHT_RED@@", "\x1b[91m"},
                   {"@@LIGHT_MAGENTA@@", "\x1b[95m"},
                   {nullptr, nullptr}};

static constexpr const char* kDefaultColor = "\x1b[0m";

const char* ParseColorToken(const char*& text, const char*& currentColor)
{
    for (int i = 0; ColorTokens[i].name; ++i)
    {
        const size_t len = strlen(ColorTokens[i].name);
        if (strncmp(text, ColorTokens[i].name, len) == 0)
        {
            currentColor = ColorTokens[i].ansi;
            text += len;
            return currentColor;
        }
    }
    return currentColor;
}

static void WriteAll(int fd, const char* p, size_t n)
{
    while (fd >= 0 && n > 0)
    {
        const ssize_t w = ::write(fd, p, n);
        if (w < 0)
        {
            if (errno == EINTR)
                continue;
            return;
        }
        p += w;
        n -= static_cast<size_t>(w);
    }
}

static bool StderrIsTty()
{
    static const bool tty = ::isatty(STDERR_FILENO) == 1;
    return tty;
}

static void Emit(const char* p, size_t n)
{
    WriteAll(ConsoleFd, p, n);
    if (StderrIsTty())
        WriteAll(STDERR_FILENO, p, n);
}

static void Emit(const char* s)
{
    Emit(s, strlen(s));
}

bool EnsureConsole()
{
    if (ConsoleFd >= 0)
        return true;
    const std::string path = sober::port::data_path("console.log");
    ConsoleFd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    return ConsoleFd >= 0;
}

void WriteToConsole(const char* text, const char* color)
{
    if (!text || !EnsureConsole())
        return;

    std::string out;
    out.reserve(strlen(text) + 32);
    out += color ? color : kDefaultColor;

    const char* cursor = text;
    while (*cursor)
    {
        if (cursor[0] == '@' && cursor[1] == '@')
        {
            const char* before = cursor;
            const char* newColor = color;
            ParseColorToken(cursor, newColor);
            if (cursor != before)
            {
                out += newColor;
                color = newColor;
                continue;
            }
        }
        out.push_back(*cursor++);
    }
    out += kDefaultColor;
    out.push_back('\n');
    Emit(out.data(), out.size());
}

int rconsolecreate(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);

    EnsureConsole();
    ConsoleVisible = true;
    SetConsoleFocusHeld(true);
    return 0;
}

int rconsoledestroy(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);

    if (ConsoleFd >= 0)
    {
        ::close(ConsoleFd);
        ConsoleFd = -1;
    }

    ConsoleVisible = true;
    ConsoleTopmost = false;
    SetConsoleFocusHeld(false);
    return 0;
}

int rconsoleclear(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);

    if (!EnsureConsole())
        return 0;
    
    if (::ftruncate(ConsoleFd, 0) != 0)
    {
        
    }
    Emit("\x1b[2J\x1b[H");
    return 0;
}

int rconsoleprint(lua_State* L)
{
    luaL_checkany(L, 1);

    std::string text;
    if (lua_isstring(L, 1) || lua_isnumber(L, 1))
    {
        const char* str = lua_tostring(L, 1);
        if (str)
            text = str;
    }
    else
    {
        lua_getglobal(L, "tostring");
        lua_pushvalue(L, 1);
        lua_call(L, 1, 1);
        const char* str = lua_tostring(L, -1);
        if (str)
            text = str;
        lua_pop(L, 1);
    }

    
    bool escape = true;
    if (!lua_isnone(L, 3))
        escape = lua_toboolean(L, 3) != 0;

    std::lock_guard<std::mutex> lock(ConsoleMutex);
    if (!EnsureConsole())
        return 0;

    WriteToConsole(text.c_str(), kDefaultColor);
    return 0;
}

int rconsoleinfo(lua_State* L)
{
    luaL_checkany(L, 1);

    std::string text;
    lua_getglobal(L, "tostring");
    lua_pushvalue(L, 1);
    lua_call(L, 1, 1);
    const char* str = lua_tostring(L, -1);
    if (str)
        text = str;
    lua_pop(L, 1);

    std::lock_guard<std::mutex> lock(ConsoleMutex);
    if (!EnsureConsole())
        return 0;

    
    std::string output = "@@CYAN@@@@LIGHT_BLUE@@[INFO]@@RESET@@ " + text;
    WriteToConsole(output.c_str(), "\x1b[96m");
    return 0;
}

int rconsolewarn(lua_State* L)
{
    luaL_checkany(L, 1);

    std::string text;
    lua_getglobal(L, "tostring");
    lua_pushvalue(L, 1);
    lua_call(L, 1, 1);
    const char* str = lua_tostring(L, -1);
    if (str)
        text = str;
    lua_pop(L, 1);

    std::lock_guard<std::mutex> lock(ConsoleMutex);
    if (!EnsureConsole())
        return 0;

    std::string output = "@@YELLOW@@@@LIGHT_GREEN@@[WARN]@@RESET@@ " + text;
    WriteToConsole(output.c_str(), "\x1b[93m");
    return 0;
}

int rconsoleerr(lua_State* L)
{
    luaL_checkany(L, 1);

    std::string text;
    lua_getglobal(L, "tostring");
    lua_pushvalue(L, 1);
    lua_call(L, 1, 1);
    const char* str = lua_tostring(L, -1);
    if (str)
        text = str;
    lua_pop(L, 1);

    {
        std::lock_guard<std::mutex> lock(ConsoleMutex);
        if (EnsureConsole())
        {
            std::string output = "@@RED@@@@LIGHT_RED@@[ERROR]@@RESET@@ " + text;
            WriteToConsole(output.c_str(), "\x1b[91m");
        }
    }

    
    lua_pushstring(L, text.c_str());
    return 1;
}

int rconsoleinput(lua_State* L)
{
    std::string fifo;
    {
        std::lock_guard<std::mutex> lock(ConsoleMutex);
        if (!EnsureConsole())
        {
            lua_pushstring(L, "");
            return 1;
        }
        Emit("> ");
        fifo = sober::port::data_path("console.in");
        struct stat st{};
        if (::stat(fifo.c_str(), &st) != 0)
            ::mkfifo(fifo.c_str(), 0600);
        else if (!S_ISFIFO(st.st_mode))
        {
            lua_pushstring(L, "");
            return 1;
        }
    }

    
    std::string line;
    const int fd = ::open(fifo.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0)
    {
        char ch = 0;
        while (line.size() < 4095)
        {
            const ssize_t r = ::read(fd, &ch, 1);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0 || ch == '\n')
                break;
            line.push_back(ch);
        }
        ::close(fd);
    }
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
        line.pop_back();

    lua_pushlstring(L, line.data(), line.size());
    return 1;
}

int rconsolename(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);

    size_t len = 0;
    const char* name = luaL_checklstring(L, 1, &len);

    if (EnsureConsole() && name)
    {
        
        std::string title = "\x1b]0;";
        for (size_t i = 0; i < std::min(len, static_cast<size_t>(255)); ++i)
            if (static_cast<unsigned char>(name[i]) >= 0x20 && name[i] != 0x7f)
                title.push_back(name[i]);
        title += "\x07";
        Emit(title.data(), title.size());
    }

    return 0;
}

int rconsoleshow(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);
    EnsureConsole();
    ConsoleVisible = true;
    SetConsoleFocusHeld(true);
    return 0;
}

int rconsolehide(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);
    ConsoleVisible = false;
    SetConsoleFocusHeld(false);
    return 0;
}

int rconsoletoggle(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);
    ConsoleVisible = !ConsoleVisible;
    SetConsoleFocusHeld(ConsoleVisible);
    return 0;
}

int rconsoletop(lua_State* L)
{
    std::lock_guard<std::mutex> lock(ConsoleMutex);
    ConsoleTopmost = lua_isnone(L, 1) ? true : lua_toboolean(L, 1) != 0;
    return 0;
}

void ResetLibraryState()
{
    
    std::lock_guard<std::mutex> lock(ConsoleMutex);
    ConsoleVisible = true;
    ConsoleTopmost = false;
    SetConsoleFocusHeld(false);
}

void register_lib(lua_State* L)
{
    funcnameinc = 0;

    
    Environment->make_aliases(L, rconsolecreate, funcnameinc++, {"rconsolecreate", "consolecreate"});

    
    Environment->make_aliases(L, rconsoledestroy, funcnameinc++, {"rconsoledestroy", "consoledestroy"});

    
    Environment->make_aliases(L, rconsoleclear, funcnameinc++, {"rconsoleclear", "consoleclear"});

    
    Environment->make_aliases(L, rconsoleprint, funcnameinc++, {"rconsoleprint", "consoleprint"});

    
    Environment->make_global(L, "rconsoleinfo", rconsoleinfo, funcnameinc++);

    
    Environment->make_global(L, "rconsolewarn", rconsolewarn, funcnameinc++);

    
    Environment->make_global(L, "rconsoleerr", rconsoleerr, funcnameinc++);
    Environment->make_global(L, "rconsoleerror", rconsoleerr, funcnameinc++);

    
    Environment->make_aliases(L, rconsoleinput, funcnameinc++, {"rconsoleinput", "consoleinput"});

    
    Environment->make_aliases(L, rconsolename, funcnameinc++, {"rconsolename", "rconsolesettitle", "consolesettitle"});

    
    Environment->make_global(L, "rconsoleshow", rconsoleshow, funcnameinc++);

    
    Environment->make_global(L, "rconsolehide", rconsolehide, funcnameinc++);

    
    Environment->make_global(L, "rconsoletoggle", rconsoletoggle, funcnameinc++);

    
    Environment->make_global(L, "rconsoletop", rconsoletop, funcnameinc++);

    
    Environment->make_global(L, "rconsolehidden", rconsolehide, funcnameinc++);
}
} 
