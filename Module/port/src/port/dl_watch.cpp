#include "port/dl_watch.hpp"

#include "port/hook.hpp"

#include <dlfcn.h>
#include <elf.h>

#include <cstring>
#include <mutex>
#include <vector>

namespace sober::port::dl_watch
{
namespace
{
struct Watch
{
    std::string needle;
    Callback cb;
    void* ctx;
    std::vector<const link_map*> seen; 
};

std::recursive_mutex g_mu; 
std::vector<Watch*> g_watches;
r_debug* g_rdebug = nullptr;
void (*g_origBrk)() = nullptr;
bool g_hooked = false;
thread_local bool t_inScan = false;

bool InList(const link_map* m)
{
    for (const link_map* l = g_rdebug ? g_rdebug->r_map : nullptr; l; l = l->l_next)
        if (l == m)
            return true;
    return false;
}

void ScanOne(Watch& w)
{
    
    for (size_t i = 0; i < w.seen.size();)
    {
        if (!InList(w.seen[i]))
        {
            w.seen[i] = w.seen.back();
            w.seen.pop_back();
        }
        else
            ++i;
    }
    for (const link_map* l = g_rdebug->r_map; l; l = l->l_next)
    {
        if (!l->l_name || !std::strstr(l->l_name, w.needle.c_str()))
            continue;
        bool known = false;
        for (const link_map* s : w.seen)
            known |= (s == l);
        if (known)
            continue;
        w.seen.push_back(l);
        w.cb(l, w.ctx);
    }
}

void ScanAll()
{
    if (t_inScan || !g_rdebug)
        return;
    t_inScan = true;
    {
        std::lock_guard<std::recursive_mutex> lock(g_mu);
        for (Watch* w : g_watches)
            ScanOne(*w);
    }
    t_inScan = false;
}

void OnDebugState()
{
    if (g_rdebug && g_rdebug->r_state == r_debug::RT_CONSISTENT)
        ScanAll();
    g_origBrk();
}

uintptr_t DynPtr(const link_map* m, ElfW(Addr) v)
{
    
    return v < m->l_addr ? m->l_addr + v : v;
}
} 

void* find_symbol(const link_map* map, const char* name)
{
    if (!map || !map->l_ld || !name)
        return nullptr;
    const ElfW(Sym)* symtab = nullptr;
    const char* strtab = nullptr;
    const uint32_t* gnuHash = nullptr;
    const uint32_t* sysvHash = nullptr;
    size_t strsz = 0;
    for (const ElfW(Dyn)* d = map->l_ld; d->d_tag != DT_NULL; ++d)
    {
        switch (d->d_tag)
        {
        case DT_SYMTAB:
            symtab = reinterpret_cast<const ElfW(Sym)*>(DynPtr(map, d->d_un.d_ptr));
            break;
        case DT_STRTAB:
            strtab = reinterpret_cast<const char*>(DynPtr(map, d->d_un.d_ptr));
            break;
        case DT_STRSZ:
            strsz = d->d_un.d_val;
            break;
        case DT_GNU_HASH:
            gnuHash = reinterpret_cast<const uint32_t*>(DynPtr(map, d->d_un.d_ptr));
            break;
        case DT_HASH:
            sysvHash = reinterpret_cast<const uint32_t*>(DynPtr(map, d->d_un.d_ptr));
            break;
        default:
            break;
        }
    }
    if (!symtab || !strtab)
        return nullptr;

    auto match = [&](uint32_t idx) -> void*
    {
        const ElfW(Sym)& s = symtab[idx];
        if (s.st_shndx == SHN_UNDEF || s.st_value == 0 || s.st_name >= strsz)
            return nullptr;
        const int type = ELF64_ST_TYPE(s.st_info);
        if (type != STT_FUNC && type != STT_OBJECT && type != STT_GNU_IFUNC && type != STT_NOTYPE)
            return nullptr;
        if (std::strcmp(strtab + s.st_name, name) != 0)
            return nullptr;
        if (type == STT_GNU_IFUNC)
            return nullptr; 
        return reinterpret_cast<void*>(map->l_addr + s.st_value);
    };

    if (gnuHash)
    {
        const uint32_t nbuckets = gnuHash[0], symoffset = gnuHash[1], bloomSize = gnuHash[2];
        if (nbuckets == 0)
            return nullptr;
        const auto* bloom = reinterpret_cast<const ElfW(Addr)*>(gnuHash + 4);
        const uint32_t* buckets = reinterpret_cast<const uint32_t*>(bloom + bloomSize);
        const uint32_t* chain = buckets + nbuckets;
        uint32_t h = 5381;
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p; ++p)
            h = h * 33 + *p;
        uint32_t i = buckets[h % nbuckets];
        if (i < symoffset)
            return nullptr;
        for (;; ++i)
        {
            const uint32_t ch = chain[i - symoffset];
            if ((ch | 1) == (h | 1))
                if (void* r = match(i))
                    return r;
            if (ch & 1)
                break;
        }
        return nullptr;
    }
    if (sysvHash)
    {
        const uint32_t nbucket = sysvHash[0];
        const uint32_t* bucket = sysvHash + 2;
        const uint32_t* chain = bucket + nbucket;
        uint32_t h = 0;
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p; ++p)
        {
            h = (h << 4) + *p;
            const uint32_t g = h & 0xF0000000u;
            if (g)
                h ^= g >> 24;
            h &= ~g;
        }
        for (uint32_t i = bucket[h % nbucket]; i != STN_UNDEF; i = chain[i])
            if (void* r = match(i))
                return r;
    }
    return nullptr;
}

bool watch(const char* needle, Callback cb, void* ctx, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!needle || !*needle || !cb)
    {
        err = "invalid arguments";
        return false;
    }
    std::lock_guard<std::recursive_mutex> lock(g_mu);
    if (!g_rdebug)
    {
        g_rdebug = static_cast<r_debug*>(dlsym(RTLD_DEFAULT, "_r_debug"));
        if (!g_rdebug || !g_rdebug->r_brk)
        {
            g_rdebug = nullptr;
            err = "_r_debug not found";
            return false;
        }
    }
    if (!g_hooked)
    {
        std::string herr;
        if (!hook::install(reinterpret_cast<void*>(g_rdebug->r_brk), reinterpret_cast<void*>(&OnDebugState),
                           reinterpret_cast<void**>(&g_origBrk), &herr))
        {
            err = "r_brk hook failed: " + herr;
            return false;
        }
        g_hooked = true;
    }
    auto* w = new Watch{needle, cb, ctx, {}};
    g_watches.push_back(w);
    
    
    struct Ctx
    {
        Watch* w;
        bool done;
    } c{w, false};
    dl_iterate_phdr(
        [](dl_phdr_info*, size_t, void* p) -> int
        {
            auto* c = static_cast<Ctx*>(p);
            if (!c->done)
            {
                t_inScan = true;
                ScanOne(*c->w);
                t_inScan = false;
                c->done = true;
            }
            return 1; 
        },
        &c);
    return true;
}
} 
