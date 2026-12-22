#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

namespace
{
struct Region
{
    uintptr_t start, end;
    DWORD protect;
    DWORD type;
};

std::mutex g_mu;
std::vector<Region> g_regions;
ULONGLONG g_stamp = 0;

DWORD to_protect(const char* p)
{
    const bool r = p[0] == 'r', w = p[1] == 'w', x = p[2] == 'x', priv = p[3] == 'p';
    if (!r && !w && !x)
        return PAGE_NOACCESS;
    if (x)
        return w ? (priv ? PAGE_EXECUTE_WRITECOPY : PAGE_EXECUTE_READWRITE) : (r ? PAGE_EXECUTE_READ : PAGE_EXECUTE);
    return w ? (priv ? PAGE_WRITECOPY : PAGE_READWRITE) : PAGE_READONLY;
}


void refresh_locked()
{
    std::vector<char> buf;
    buf.reserve(3 * 1024 * 1024);
    const int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return;
    char tmp[65536];
    for (;;)
    {
        const ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n <= 0)
            break;
        buf.insert(buf.end(), tmp, tmp + n);
    }
    close(fd);
    buf.push_back('\0');
    std::vector<Region> out;
    out.reserve(65536);

    auto parse_hex = [](const char*& cur, unsigned long& val) -> bool {
        unsigned long v = 0;
        const char* start = cur;
        while (*cur)
        {
            const unsigned char c = static_cast<unsigned char>(*cur);
            if (c >= '0' && c <= '9')
                v = (v << 4) | (c - '0');
            else if (c >= 'a' && c <= 'f')
                v = (v << 4) | (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v = (v << 4) | (c - 'A' + 10);
            else
                break;
            ++cur;
        }
        val = v;
        return cur != start;
    };

    const char* p = buf.data();
    while (*p)
    {
        const char* nl = std::strchr(p, '\n');
        const char* cur = p;
        unsigned long s = 0, e = 0;
        if (parse_hex(cur, s) && *cur == '-' && parse_hex(++cur, e) && *cur == ' ')
        {
            ++cur;
            char perms[5] = {};
            for (int i = 0; i < 4 && *cur && *cur != ' ' && *cur != '\n'; ++i, ++cur)
                perms[i] = *cur;
            
            for (int field = 0; field < 3; ++field)
            {
                while (*cur == ' ')
                    ++cur;
                while (*cur && *cur != ' ' && *cur != '\n')
                    ++cur;
            }
            while (*cur == ' ')
                ++cur;
            const bool image = (*cur == '/');
            out.push_back({s, e, to_protect(perms), image ? DWORD(MEM_IMAGE) : DWORD(MEM_PRIVATE)});
        }
        if (!nl)
            break;
        p = nl + 1;
    }
    g_regions.swap(out);
    g_stamp = GetTickCount64();
}

const Region* find_locked(uintptr_t a)
{
    auto it = std::upper_bound(g_regions.begin(), g_regions.end(), a,
                               [](uintptr_t v, const Region& r) { return v < r.start; });
    if (it == g_regions.begin())
        return nullptr;
    --it;
    return a < it->end ? &*it : nullptr;
}
} 

#include <sys/syscall.h>
#include <sys/uio.h>

SIZE_T VirtualQuery(LPCVOID address, PMEMORY_BASIC_INFORMATION info, SIZE_T length)
{
    if (!info || length < sizeof(MEMORY_BASIC_INFORMATION))
        return 0;
    const uintptr_t a = reinterpret_cast<uintptr_t>(address);
    std::lock_guard<std::mutex> lk(g_mu);
    const bool fresh = (GetTickCount64() - g_stamp) < 1000;
    const Region* r = find_locked(a);
    auto probe_readable = [address]() -> bool {
        unsigned char probe = 0;
        iovec local{&probe, 1};
        iovec remote{const_cast<void*>(address), 1};
        return ::syscall(SYS_process_vm_readv, ::getpid(), &local, 1UL, &remote, 1UL, 0UL) == 1;
    };
    if (!r)
    {
        
        if (g_regions.empty() || probe_readable())
        {
            refresh_locked();
            r = find_locked(a);
        }
    }
    else if (!fresh && r->protect != PAGE_NOACCESS && !probe_readable())
    {
        
        refresh_locked();
        r = find_locked(a);
    }
    if (!r)
    {
        
        info->BaseAddress = reinterpret_cast<PVOID>(a & ~uintptr_t(0xFFF));
        info->AllocationBase = nullptr;
        info->AllocationProtect = 0;
        info->RegionSize = 0x1000;
        info->State = MEM_FREE;
        info->Protect = PAGE_NOACCESS;
        info->Type = 0;
        return sizeof(MEMORY_BASIC_INFORMATION);
    }
    info->BaseAddress = reinterpret_cast<PVOID>(r->start);
    info->AllocationBase = reinterpret_cast<PVOID>(r->start);
    info->AllocationProtect = r->protect;
    info->RegionSize = r->end - r->start;
    info->State = MEM_COMMIT;
    info->Protect = r->protect;
    info->Type = r->type;
    return sizeof(MEMORY_BASIC_INFORMATION);
}

#include <sys/syscall.h>
#include <sys/uio.h>

BOOL IsBadReadPtr(const void* p, UINT_PTR size)
{
    if (p == nullptr)
        return size != 0 ? TRUE : FALSE;
    if (size == 0)
        return FALSE;
    const uintptr_t start = reinterpret_cast<uintptr_t>(p);
    if (start + size < start)
        return TRUE;
    
    const uintptr_t page = static_cast<uintptr_t>(::sysconf(_SC_PAGESIZE));
    for (uintptr_t a = start; a < start + size; a = (a & ~(page - 1)) + page)
    {
        unsigned char b = 0;
        iovec local{&b, 1};
        iovec remote{reinterpret_cast<void*>(a), 1};
        if (::syscall(SYS_process_vm_readv, ::getpid(), &local, 1UL, &remote, 1UL, 0UL) != 1)
            return TRUE;
    }
    const uintptr_t last = start + size - 1;
    unsigned char b = 0;
    iovec local{&b, 1};
    iovec remote{reinterpret_cast<void*>(last), 1};
    return ::syscall(SYS_process_vm_readv, ::getpid(), &local, 1UL, &remote, 1UL, 0UL) == 1 ? FALSE : TRUE;
}

#include <time.h>

void GetLocalTime(LPSYSTEMTIME st)
{
    if (!st)
        return;
    timespec ts{};
    ::clock_gettime(CLOCK_REALTIME, &ts);
    tm lt{};
    ::localtime_r(&ts.tv_sec, &lt);
    st->wYear = static_cast<WORD>(lt.tm_year + 1900);
    st->wMonth = static_cast<WORD>(lt.tm_mon + 1);
    st->wDayOfWeek = static_cast<WORD>(lt.tm_wday);
    st->wDay = static_cast<WORD>(lt.tm_mday);
    st->wHour = static_cast<WORD>(lt.tm_hour);
    st->wMinute = static_cast<WORD>(lt.tm_min);
    st->wSecond = static_cast<WORD>(lt.tm_sec);
    st->wMilliseconds = static_cast<WORD>(ts.tv_nsec / 1000000L);
}
