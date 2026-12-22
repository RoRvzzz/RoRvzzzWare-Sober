#include "port/threads.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace sober::port
{
namespace
{
std::string ReadSmallFile(const char* path)
{
    std::string out;
    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return out;
    char buf[4096];
    for (;;)
    {
        const ssize_t r = ::read(fd, buf, sizeof(buf));
        if (r <= 0)
            break;
        out.append(buf, static_cast<size_t>(r));
        if (out.size() > (8u << 20))
            break;
    }
    ::close(fd);
    return out;
}

struct MapLine
{
    uintptr_t lo, hi, off;
    std::string path;
};

bool ParseMapLine(const char* line, const char* eol, MapLine& m)
{
    char* end = nullptr;
    m.lo = std::strtoull(line, &end, 16);
    if (!end || *end != '-')
        return false;
    m.hi = std::strtoull(end + 1, &end, 16);
    
    while (end < eol && *end == ' ')
        ++end;
    while (end < eol && *end != ' ')
        ++end;
    m.off = std::strtoull(end, &end, 16);
    for (int field = 0; field < 2; ++field) 
    {
        while (end < eol && *end == ' ')
            ++end;
        while (end < eol && *end != ' ')
            ++end;
    }
    while (end < eol && *end == ' ')
        ++end;
    m.path.assign(end, static_cast<size_t>(eol - end));
    return true;
}

template <typename F> void ForEachMap(F&& f)
{
    const std::string maps = ReadSmallFile("/proc/self/maps");
    const char* p = maps.data();
    const char* end = p + maps.size();
    while (p < end)
    {
        const char* eol = static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(end - p)));
        if (!eol)
            eol = end;
        MapLine m;
        if (ParseMapLine(p, eol, m) && f(m))
            return;
        p = eol + 1;
    }
}
} 

std::vector<pid_t> list_threads()
{
    std::vector<pid_t> out;
    DIR* d = ::opendir("/proc/self/task");
    if (!d)
        return out;
    while (dirent* e = ::readdir(d))
    {
        if (e->d_name[0] < '0' || e->d_name[0] > '9')
            continue;
        out.push_back(static_cast<pid_t>(std::atoi(e->d_name)));
    }
    ::closedir(d);
    return out;
}

ThreadSample sample_thread(pid_t tid)
{
    ThreadSample s;
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/self/task/%d/syscall", static_cast<int>(tid));
    const std::string text = ReadSmallFile(path);
    if (text.empty())
        return s;
    if (text.rfind("running", 0) == 0)
    {
        s.ok = true;
        s.running = true;
        return s;
    }
    
    std::vector<unsigned long long> v;
    const char* p = text.c_str();
    while (*p)
    {
        char* e = nullptr;
        const unsigned long long x = std::strtoull(p, &e, 0);
        if (e == p)
            break;
        v.push_back(x);
        p = e;
        while (*p == ' ' || *p == '\n')
            ++p;
    }
    if (v.size() < 3)
        return s;
    s.ok = true;
    s.syscall = static_cast<long>(static_cast<long long>(v[0]));
    s.sp = static_cast<uintptr_t>(v[v.size() - 2]);
    s.pc = static_cast<uintptr_t>(v[v.size() - 1]);
    return s;
}

void describe_address(uintptr_t addr, char* out, size_t outSize)
{
    if (!out || !outSize)
        return;
    std::snprintf(out, outSize, "unknown");
    ForEachMap([&](const MapLine& m) {
        if (addr < m.lo || addr >= m.hi)
            return false;
        if (!m.path.empty())
        {
            const size_t slash = m.path.rfind('/');
            const std::string name = slash == std::string::npos ? m.path : m.path.substr(slash + 1);
            std::snprintf(out, outSize, "%s+0x%llX", name.c_str(),
                          static_cast<unsigned long long>(addr - m.lo + m.off));
        }
        else
        {
            std::snprintf(out, outSize, "[anon 0x%llX]+0x%llX", static_cast<unsigned long long>(m.lo),
                          static_cast<unsigned long long>(addr - m.lo));
        }
        return true;
    });
}

bool module_span(const void* addr_in_module, uintptr_t& lo, uintptr_t& hi)
{
    lo = hi = 0;
    const uintptr_t a = reinterpret_cast<uintptr_t>(addr_in_module);
    std::string path;
    ForEachMap([&](const MapLine& m) {
        if (a >= m.lo && a < m.hi)
        {
            path = m.path;
            return true;
        }
        return false;
    });
    if (path.empty() || path[0] == '[')
        return false;
    ForEachMap([&](const MapLine& m) {
        if (m.path == path)
        {
            if (!lo || m.lo < lo)
                lo = m.lo;
            if (m.hi > hi)
                hi = m.hi;
        }
        return false;
    });
    return lo != 0 && hi > lo;
}

bool read_self(uintptr_t addr, void* out, size_t size)
{
    if (!addr || !out)
        return false;
    iovec local{out, size};
    iovec remote{reinterpret_cast<void*>(addr), size};
    return ::syscall(SYS_process_vm_readv, ::getpid(), &local, 1UL, &remote, 1UL, 0UL) == static_cast<long>(size);
}
} 
