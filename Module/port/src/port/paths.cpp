#include "port/paths.hpp"

#include <cerrno>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace sober::port
{
bool make_dirs(const std::string& path)
{
    if (path.empty())
        return false;
    std::string cur;
    cur.reserve(path.size());
    for (size_t i = 0; i < path.size(); ++i)
    {
        cur.push_back(path[i]);
        if ((path[i] == '/' && i != 0) || i + 1 == path.size())
        {
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST)
                return false;
        }
    }
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool file_exists(const std::string& path)
{
    return ::access(path.c_str(), F_OK) == 0;
}

const std::string& data_dir()
{
    static const std::string dir = []
    {
        std::string base;
        if (const char* x = std::getenv("XDG_DATA_HOME"); x && *x)
            base = x;
        else if (const char* h = std::getenv("HOME"); h && *h)
            base = std::string(h) + "/.local/share";
        else
            base = ".";
        while (base.size() > 1 && base.back() == '/')
            base.pop_back();
        std::string d = base + "/RoRvzzzWare";
        make_dirs(d);
        return d;
    }();
    return dir;
}

std::string content_dir()
{
    if (const char* o = std::getenv("ORION_CONTENT_DIR"); o && *o)
        return o;
    const char* x = std::getenv("XDG_DATA_HOME");
    std::string base;
    if (x && *x)
        base = x;
    else if (const char* h = std::getenv("HOME"); h && *h)
        base = std::string(h) + "/.var/app/org.vinegarhq.Sober/data";
    if (base.empty())
        return {};
    const std::string overlay = base + "/sober/asset_overlay";
    struct stat st{};
    if (::stat(overlay.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return {};
    const std::string content = overlay + "/content";
    make_dirs(content);
    return content;
}

std::string data_path(const char* name)
{
    return data_dir() + "/" + (name ? name : "");
}
} 
