#include "port/clipboard.hpp"

#include "port/paths.hpp"
#include "port/wl_clipboard.hpp"

#include <cstdio>
#include <mutex>

namespace sober::port
{
namespace
{
std::mutex g_mu;
std::string g_value;
bool g_has = false;
} 

bool clipboard_set(const std::string& utf8)
{
    
    wl_clipboard::set_text(utf8);
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_value = utf8;
        g_has = true;
    }
    const std::string path = data_path("clipboard.txt");
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(utf8.data(), 1, utf8.size(), f) == utf8.size();
    return std::fclose(f) == 0 && ok;
}

std::string clipboard_get()
{
    {
        std::string sys;
        if (wl_clipboard::get_text(sys))
            return sys;
    }
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_has)
            return g_value;
    }
    std::string out;
    const std::string path = data_path("clipboard.txt");
    if (FILE* f = std::fopen(path.c_str(), "rb"))
    {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0 && out.size() < (16u << 20))
            out.append(buf, n);
        std::fclose(f);
    }
    return out;
}
} 
