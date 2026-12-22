#include "platform/rbx_module.hpp"

#include <elf.h>
#include <fcntl.h>
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include <cstring>
#include <string>
#include <vector>

namespace sober::platform
{
namespace
{

bool read_mem(int, uintptr_t addr, void* out, size_t len)
{
    iovec local{out, len};
    iovec remote{reinterpret_cast<void*>(addr), len};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(len);
}

bool probe_elf(int fd, uintptr_t base, ModuleRegion& out)
{
    Elf64_Ehdr eh{};
    if (!read_mem(fd, base, &eh, sizeof(eh)))
        return false;
    if (std::memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 || eh.e_ident[EI_CLASS] != ELFCLASS64 ||
        eh.e_machine != EM_X86_64 || eh.e_type != ET_DYN || eh.e_phentsize != sizeof(Elf64_Phdr) ||
        eh.e_phnum == 0 || eh.e_phnum > 64 || eh.e_phoff > 0x10000)
        return false;

    Elf64_Phdr ph[64];
    if (!read_mem(fd, base + eh.e_phoff, ph, eh.e_phnum * sizeof(Elf64_Phdr)))
        return false;

    ModuleRegion region;
    region.base = base;
    uintptr_t max_end = 0;
    const Elf64_Phdr* dyn = nullptr;
    const Elf64_Phdr* note = nullptr;
    for (int i = 0; i < eh.e_phnum; ++i)
    {
        const Elf64_Phdr& p = ph[i];
        if (p.p_type == PT_LOAD)
        {
            if (p.p_memsz > 0x40000000 || p.p_vaddr > 0x40000000)
                return false; 
            max_end = std::max<uintptr_t>(max_end, p.p_vaddr + p.p_memsz);
            if ((p.p_flags & PF_X) && region.text == 0)
            {
                region.text = base + p.p_vaddr;
                region.text_size = p.p_memsz;
            }
        }
        else if (p.p_type == PT_DYNAMIC)
            dyn = &p;
        else if (p.p_type == PT_NOTE && !note)
            note = &p;
    }
    if (!dyn || max_end == 0 || dyn->p_memsz > 0x10000)
        return false;
    region.size = max_end;

    
    
    Elf64_Dyn dents[0x10000 / sizeof(Elf64_Dyn)];
    const size_t ndyn = dyn->p_memsz / sizeof(Elf64_Dyn);
    if (!read_mem(fd, base + dyn->p_vaddr, dents, ndyn * sizeof(Elf64_Dyn)))
        return false;
    uintptr_t strtab = 0, soname = UINTPTR_MAX;
    for (size_t i = 0; i < ndyn && dents[i].d_tag != DT_NULL; ++i)
    {
        if (dents[i].d_tag == DT_STRTAB)
            strtab = dents[i].d_un.d_ptr;
        else if (dents[i].d_tag == DT_SONAME)
            soname = dents[i].d_un.d_val;
    }
    if (!strtab || soname == UINTPTR_MAX)
        return false;
    const uintptr_t str_abs = (strtab >= base && strtab < base + max_end) ? strtab : base + strtab;
    if (str_abs < base || str_abs + soname + 13 > base + max_end)
        return false;
    char name[13] = {};
    if (!read_mem(fd, str_abs + soname, name, sizeof(name)) || std::memcmp(name, "libroblox.so", 13) != 0)
        return false;

    
    if (note && note->p_memsz <= 0x1000)
    {
        uint8_t nb[0x1000];
        if (read_mem(fd, base + note->p_vaddr, nb, note->p_memsz))
        {
            size_t p = 0;
            while (p + 12 <= note->p_memsz)
            {
                uint32_t nsz, dsz, type;
                std::memcpy(&nsz, nb + p, 4);
                std::memcpy(&dsz, nb + p + 4, 4);
                std::memcpy(&type, nb + p + 8, 4);
                p += 12;
                const size_t name_at = p;
                p += (nsz + 3u) & ~3u;
                const size_t desc_at = p;
                p += (dsz + 3u) & ~3u;
                if (p > note->p_memsz)
                    break;
                if (type == NT_GNU_BUILD_ID && nsz == 4 && std::memcmp(nb + name_at, "GNU", 4) == 0 && dsz <= 64)
                {
                    static const char hexd[] = "0123456789abcdef";
                    for (uint32_t k = 0; k < dsz; ++k)
                    {
                        region.build_id.push_back(hexd[nb[desc_at + k] >> 4]);
                        region.build_id.push_back(hexd[nb[desc_at + k] & 15]);
                    }
                    break;
                }
            }
        }
    }

    out = std::move(region);
    return true;
}
} 

namespace
{

bool parse_pattern(const char* pattern, std::vector<uint8_t>& bytes, std::vector<bool>& mask)
{
    for (const char* p = pattern; *p;)
    {
        if (*p == ' ')
        {
            ++p;
            continue;
        }
        if (*p == '?')
        {
            bytes.push_back(0);
            mask.push_back(false);
            ++p;
            if (*p == '?')
                ++p;
            continue;
        }

        auto hex = [](char c) -> int {
            if (c >= '0' && c <= '9')
                return c - '0';
            if (c >= 'a' && c <= 'f')
                return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')
                return c - 'A' + 10;
            return -1;
        };
        const int hi = hex(p[0]);
        const int lo = p[1] ? hex(p[1]) : -1;
        if (hi < 0 || lo < 0)
            return false;
        bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
        mask.push_back(true);
        p += 2;
    }
    return !bytes.empty();
}
} 

void debug_dump_elves()
{
    const char* d = std::getenv("SOBER_MODULE_DEBUG");
    if (!d || d[0] != '1')
        return;
    FILE* maps = std::fopen("/proc/self/maps", "re");
    if (!maps)
        return;
    
    
    
    const int mem = -1;
    char line[512];
    unsigned long prev_end = 0, span_start = 0, best = 0, best_start = 0;
    int elves = 0, lines = 0;
    while (std::fgets(line, sizeof(line), maps))
    {
        ++lines;
        unsigned long start = 0, end = 0, offset = 0;
        char perms[5] = {};
        int name_at = 0;
        if (std::sscanf(line, "%lx-%lx %4s %lx %*s %*s %n", &start, &end, perms, &offset, &name_at) < 4)
            continue;
        if (perms[2] == 'x')
        {
            if (start != prev_end)
                span_start = start;
            if (end - span_start > best)
            {
                best = end - span_start;
                best_start = span_start;
            }
            prev_end = end;
        }
        if (perms[0] != 'r')
            continue;
        unsigned char hdr[20] = {};
        if (!read_mem(mem, start, hdr, sizeof(hdr)) || std::memcmp(hdr, ELFMAG, SELFMAG) != 0)
            continue;
        ++elves;
        ModuleRegion r;
        const bool ok = probe_elf(mem, start, r);
        std::fprintf(stderr, "[Sober][Debug] ELF @%lx %s type=%u mach=%u probe=%d size=0x%lx :: %s", start, perms,
                     hdr[16] | (hdr[17] << 8), hdr[18] | (hdr[19] << 8), ok ? 1 : 0, static_cast<unsigned long>(r.size),
                     name_at > 0 ? line + name_at : "\n");
    }
    std::fprintf(stderr, "[Sober][Debug] %d maps lines, %d ELF headers, largest contiguous x span 0x%lx @%lx\n", lines, elves,
                 best, best_start);
    if (best >= 0x4000000)
    {
        std::rewind(maps);
        while (std::fgets(line, sizeof(line), maps))
        {
            unsigned long start = 0, end = 0;
            if (std::sscanf(line, "%lx-%lx", &start, &end) == 2 && end > best_start - 0x10000 && start < best_start + 0x7000000)
                std::fprintf(stderr, "[Sober][Debug]   %s", line);
        }
        const unsigned long probes[] = {0x0, 0x1000, 0x100000, 0x1000000};
        for (unsigned long off : probes)
        {
            unsigned char b[16] = {};
            const bool ok = read_mem(mem, best_start + off, b, sizeof(b));
            std::fprintf(stderr, "[Sober][Debug]   +0x%lx ok=%d %02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n", off, ok,
                         b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
        }
    }
    if (mem >= 0)
        close(mem);
    std::fclose(maps);
}

bool read_self(uintptr_t addr, void* out, size_t len)
{
    return read_mem(-1, addr, out, len);
}

ModuleRegion find_roblox_module()
{
    ModuleRegion found;
    FILE* maps = std::fopen("/proc/self/maps", "re");
    if (!maps)
        return found;
    
    
    
    const int mem = -1;

    char line[512];
    int scanned = 0;
    while (std::fgets(line, sizeof(line), maps) && scanned < 200000)
    {
        ++scanned;
        unsigned long start = 0, end = 0, offset = 0;
        char perms[5] = {};
        int name_at = 0;
        if (std::sscanf(line, "%lx-%lx %4s %lx %*s %*s %n", &start, &end, perms, &offset, &name_at) < 4)
            continue;
        if (perms[0] != 'r' || end - start < 0x1000)
            continue;
        
        
        
        const char* nm = name_at > 0 ? line + name_at : "";
        if (offset != 0 || std::strncmp(nm, "/dev/", 5) == 0 || nm[0] == '[')
            continue;
        
        if (std::strncmp(nm, "/memfd:", 7) != 0)
            continue;
        ModuleRegion r;
        if (!probe_elf(mem, start, r))
            continue;
        std::string name = name_at > 0 ? std::string(line + name_at) : std::string();
        while (!name.empty() && (name.back() == '\n' || name.back() == ' '))
            name.pop_back();
        r.path = name;
        found = std::move(r);
        break;
    }
    if (mem >= 0)
        close(mem);
    std::fclose(maps);
    return found;
}

uintptr_t pattern_scan(const ModuleRegion& m, const char* pattern)
{
    if (!m.valid() || m.text == 0 || m.text_size == 0 || !pattern)
        return 0;

    std::vector<uint8_t> bytes;
    std::vector<bool> mask;
    if (!parse_pattern(pattern, bytes, mask))
        return 0;

    const auto* base = reinterpret_cast<const uint8_t*>(m.text);
    const size_t n = bytes.size();
    if (n > m.text_size)
        return 0;

    for (size_t i = 0; i + n <= m.text_size; ++i)
    {
        bool hit = true;
        for (size_t j = 0; j < n; ++j)
        {
            if (mask[j] && base[i + j] != bytes[j])
            {
                hit = false;
                break;
            }
        }
        if (hit)
            return m.text + i;
    }
    return 0;
}
} 
