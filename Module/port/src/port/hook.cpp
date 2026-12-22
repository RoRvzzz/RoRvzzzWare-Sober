#include "port/hook.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace sober::port::hook
{
namespace
{

enum : uint16_t
{
    F_MODRM = 1 << 0,
    F_I8 = 1 << 1,
    F_IZ = 1 << 2,    
    F_I16 = 1 << 3,
    F_IV = 1 << 4,    
    F_MOFFS = 1 << 5, 
    F_BAD = 1 << 6,
    F_ENTER = 1 << 7, 
    F_GRP3 = 1 << 8,  
};

constexpr std::array<uint16_t, 256> MakeOneByte()
{
    std::array<uint16_t, 256> t{};
    for (int i = 0; i < 0x40; ++i)
    {
        const int lo = i & 7;
        t[i] = lo < 4 ? F_MODRM : lo == 4 ? F_I8 : lo == 5 ? F_IZ : F_BAD;
    }
    
    for (int i = 0x60; i <= 0x62; ++i)
        t[i] = F_BAD;
    t[0x63] = F_MODRM;
    t[0x68] = F_IZ;
    t[0x69] = F_MODRM | F_IZ;
    t[0x6A] = F_I8;
    t[0x6B] = F_MODRM | F_I8;
    for (int i = 0x70; i <= 0x7F; ++i)
        t[i] = F_I8;
    t[0x80] = F_MODRM | F_I8;
    t[0x81] = F_MODRM | F_IZ;
    t[0x82] = F_BAD;
    t[0x83] = F_MODRM | F_I8;
    for (int i = 0x84; i <= 0x8F; ++i)
        t[i] = F_MODRM;
    t[0x9A] = F_BAD;
    for (int i = 0xA0; i <= 0xA3; ++i)
        t[i] = F_MOFFS;
    t[0xA8] = F_I8;
    t[0xA9] = F_IZ;
    for (int i = 0xB0; i <= 0xB7; ++i)
        t[i] = F_I8;
    for (int i = 0xB8; i <= 0xBF; ++i)
        t[i] = F_IV;
    t[0xC0] = t[0xC1] = F_MODRM | F_I8;
    t[0xC2] = F_I16;
    t[0xC6] = F_MODRM | F_I8;
    t[0xC7] = F_MODRM | F_IZ;
    t[0xC8] = F_ENTER;
    t[0xCA] = F_I16;
    t[0xCD] = F_I8;
    t[0xCE] = F_BAD;
    for (int i = 0xD0; i <= 0xD3; ++i)
        t[i] = F_MODRM;
    t[0xD4] = t[0xD5] = t[0xD6] = F_BAD;
    for (int i = 0xD8; i <= 0xDF; ++i)
        t[i] = F_MODRM;
    for (int i = 0xE0; i <= 0xE7; ++i)
        t[i] = F_I8;
    t[0xE8] = t[0xE9] = F_IZ;
    t[0xEA] = F_BAD;
    t[0xEB] = F_I8;
    t[0xF6] = F_MODRM | F_GRP3;
    t[0xF7] = F_MODRM | F_GRP3;
    t[0xFE] = t[0xFF] = F_MODRM;
    return t;
}

constexpr std::array<uint16_t, 256> MakeTwoByte()
{
    std::array<uint16_t, 256> t{};
    for (int i = 0; i < 256; ++i)
        t[i] = F_MODRM; 
    for (int b : {0x04, 0x0A, 0x0C, 0x24, 0x25, 0x26, 0x27, 0x36, 0x39, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F})
        t[b] = F_BAD;
    for (int b : {0x05, 0x06, 0x07, 0x08, 0x09, 0x0B, 0x0E, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x37, 0x77, 0xA0,
                  0xA1, 0xA2, 0xA8, 0xA9, 0xAA})
        t[b] = 0;
    for (int i = 0xC8; i <= 0xCF; ++i)
        t[i] = 0; 
    t[0x0F] = F_MODRM | F_I8; 
    for (int b : {0x70, 0x71, 0x72, 0x73, 0xA4, 0xAC, 0xBA, 0xC2, 0xC4, 0xC5, 0xC6})
        t[b] = F_MODRM | F_I8;
    for (int i = 0x80; i <= 0x8F; ++i)
        t[i] = F_IZ; 
    return t;
}

constexpr auto kOneByte = MakeOneByte();
constexpr auto kTwoByte = MakeTwoByte();

bool VexMap1HasImm(uint8_t op)
{
    return op == 0x70 || op == 0x71 || op == 0x72 || op == 0x73 || op == 0xC2 || op == 0xC4 || op == 0xC5 ||
           op == 0xC6;
}

bool ParseModRM(const uint8_t* code, size_t avail, size_t& i, Insn& out, uint8_t* regOut)
{
    if (i >= avail)
        return false;
    const uint8_t m = code[i++];
    const uint8_t mod = m >> 6, rm = m & 7;
    if (regOut)
        *regOut = (m >> 3) & 7;
    if (mod == 3)
        return true;
    uint8_t sibBase = 0xFF;
    if (rm == 4)
    {
        if (i >= avail)
            return false;
        sibBase = code[i++] & 7;
    }
    size_t disp = 0;
    if (mod == 0)
    {
        if (rm == 5)
        {
            out.ripRelative = true;
            out.dispOffset = static_cast<uint8_t>(i);
            disp = 4;
        }
        else if (rm == 4 && sibBase == 5)
            disp = 4;
    }
    else
        disp = mod == 1 ? 1 : 4;
    i += disp;
    return i <= avail;
}
} 

bool decode(const uint8_t* code, size_t avail, Insn& out)
{
    out = Insn{};
    if (!code || avail == 0)
        return false;
    if (avail > 15)
        avail = 15;

    size_t i = 0;
    bool opsize = false, addrsize = false, rexW = false;
    for (;;)
    {
        if (i >= avail)
            return false;
        const uint8_t b = code[i];
        if (b == 0x66)
            opsize = true;
        else if (b == 0x67)
            addrsize = true;
        else if (b == 0xF0 || b == 0xF2 || b == 0xF3 || b == 0x2E || b == 0x36 || b == 0x3E || b == 0x26 ||
                 b == 0x64 || b == 0x65)
        {
        }
        else
            break;
        ++i;
    }
    if (code[i] >= 0x40 && code[i] <= 0x4F)
    {
        rexW = (code[i] & 8) != 0;
        if (++i >= avail)
            return false;
    }

    const uint8_t op = code[i++];

    
    if (op == 0xC4 || op == 0xC5 || op == 0x62)
    {
        uint8_t map = 1;
        if (op == 0xC5)
            i += 1;
        else if (op == 0xC4)
        {
            if (i >= avail)
                return false;
            map = code[i] & 0x1F;
            i += 2;
        }
        else
        {
            if (i >= avail)
                return false;
            map = code[i] & 0x07;
            i += 3;
        }
        if (i >= avail)
            return false;
        const uint8_t vop = code[i++];
        if (op != 0x62 && map == 1 && vop == 0x77)
        {
            out.length = static_cast<uint8_t>(i); 
            return true;
        }
        if (map == 0 || map > 7 || (op != 0x62 && map > 3))
            return false;
        if (!ParseModRM(code, avail, i, out, nullptr))
            return false;
        if (map == 3 || (map == 1 && VexMap1HasImm(vop)))
            i += 1;
        if (i > avail)
            return false;
        out.length = static_cast<uint8_t>(i);
        return true;
    }

    uint16_t flags = 0;
    uint8_t reg = 0;
    if (op == 0x0F)
    {
        if (i >= avail)
            return false;
        const uint8_t op2 = code[i++];
        if (op2 == 0x38 || op2 == 0x3A)
        {
            if (i >= avail)
                return false;
            ++i; 
            if (!ParseModRM(code, avail, i, out, nullptr))
                return false;
            if (op2 == 0x3A)
                i += 1;
            if (i > avail)
                return false;
            out.length = static_cast<uint8_t>(i);
            return true;
        }
        flags = kTwoByte[op2];
        if (flags & F_BAD)
            return false;
        if (op2 >= 0x80 && op2 <= 0x8F)
        {
            out.branch = opsize ? BranchKind::Unsupported : BranchKind::Jcc32;
            out.jccCondition = op2 & 0x0F;
            out.relOffset = static_cast<uint8_t>(i);
            i += 4;
            if (i > avail)
                return false;
            out.length = static_cast<uint8_t>(i);
            return true;
        }
    }
    else
    {
        flags = kOneByte[op];
        if (flags & F_BAD)
            return false;
        if (op == 0x8F && i < avail && ((code[i] >> 3) & 7) != 0)
            return false; 
        if (op >= 0x70 && op <= 0x7F)
        {
            out.branch = BranchKind::Jcc8;
            out.jccCondition = op & 0x0F;
        }
        else if (op == 0xEB)
            out.branch = BranchKind::Jmp8;
        else if (op == 0xE9)
            out.branch = opsize ? BranchKind::Unsupported : BranchKind::Jmp32;
        else if (op == 0xE8)
            out.branch = opsize ? BranchKind::Unsupported : BranchKind::Call32;
        else if (op >= 0xE0 && op <= 0xE3)
            out.branch = BranchKind::Unsupported; 
        else if (op == 0xC3 || op == 0xC2)
            out.branch = BranchKind::Ret;
        if (op == 0xE8 || op == 0xE9)
        {
            out.relOffset = static_cast<uint8_t>(i);
            i += 4;
            if (i > avail)
                return false;
            out.length = static_cast<uint8_t>(i);
            return true;
        }
        if (out.branch == BranchKind::Jcc8 || out.branch == BranchKind::Jmp8)
            out.relOffset = static_cast<uint8_t>(i);
    }

    if (flags & F_MODRM)
    {
        if (!ParseModRM(code, avail, i, out, &reg))
            return false;
        if (op == 0xC7 && code[i - 1] == 0xF8 && reg == 7)
            out.branch = BranchKind::Unsupported; 
    }
    if (flags & F_I8)
        i += 1;
    if (flags & F_IZ)
        i += opsize ? 2 : 4;
    if (flags & F_I16)
        i += 2;
    if (flags & F_IV)
        i += rexW ? 8 : (opsize ? 2 : 4);
    if (flags & F_MOFFS)
        i += addrsize ? 4 : 8;
    if (flags & F_ENTER)
        i += 3;
    if ((flags & F_GRP3) && reg < 2)
        i += op == 0xF6 ? 1 : (opsize ? 2 : 4);
    if (i > avail || i > 15)
        return false;
    out.length = static_cast<uint8_t>(i);
    return true;
}

namespace
{

constexpr size_t kPage = 4096;
constexpr size_t kSlot = 256; 
constexpr int64_t kReach = 0x7FF00000; 

struct Page
{
    uint8_t* base;
    size_t used;
    bool poke = false; 
};

std::mutex g_mu;
std::vector<Page> g_pages;

bool PokeMem(void* where, const void* bytes, size_t n, std::string& err)
{
    static int fd = -2;
    if (fd == -2)
        fd = ::open("/proc/self/mem", O_RDWR | O_CLOEXEC);
    if (fd < 0)
    {
        err = std::string("open /proc/self/mem: ") + std::strerror(errno);
        return false;
    }
    const auto* p = static_cast<const uint8_t*>(bytes);
    size_t done = 0;
    while (done < n)
    {
        const ssize_t w = ::pwrite(fd, p + done, n - done, static_cast<off_t>(reinterpret_cast<uintptr_t>(where) + done));
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
        {
            err = std::string("write /proc/self/mem: ") + std::strerror(w < 0 ? errno : EIO);
            return false;
        }
        done += static_cast<size_t>(w);
    }
    __builtin___clear_cache(static_cast<char*>(where), static_cast<char*>(where) + n);
    return true;
}

long RawMprotect(uintptr_t addr, size_t len, int prot)
{
    long ret;
    __asm__ volatile("syscall"
                     : "=a"(ret)
                     : "0"(static_cast<long>(__NR_mprotect)), "D"(addr), "S"(len), "d"(static_cast<long>(prot))
                     : "rcx", "r11", "memory");
    return ret;
}

__attribute__((noinline)) bool FlipWrite(void* where, const void* bytes, size_t n, uintptr_t lo, uintptr_t hi,
                                         const std::vector<std::pair<uintptr_t, int>>& restore, std::string& err)
{
    const long r = RawMprotect(lo, hi - lo, PROT_READ | PROT_WRITE);
    if (r != 0)
    {
        err = std::string("mprotect(rw) failed: ") + std::strerror(static_cast<int>(-r));
        return false;
    }
    volatile uint8_t* d = static_cast<volatile uint8_t*>(where);
    const uint8_t* src = static_cast<const uint8_t*>(bytes);
    for (size_t i = 0; i < n; ++i)
        d[i] = src[i];
    bool ok = true;
    for (const auto& pr : restore)
        ok &= RawMprotect(pr.first, kPage, pr.second) == 0;
    __builtin___clear_cache(static_cast<char*>(where), static_cast<char*>(where) + n);
    if (!ok)
        err = "mprotect restore failed after write";
    return ok;
}

struct Installed
{
    void* target;
    uint8_t* slot;
    size_t stolen;
    uint8_t saved[32];
};
std::vector<Installed> g_hooks;

struct Mapping
{
    uintptr_t lo, hi;
    int prot;
};

std::vector<Mapping> ReadMaps()
{
    std::vector<Mapping> v;
    FILE* f = std::fopen("/proc/self/maps", "re");
    if (!f)
        return v;
    char line[512];
    while (std::fgets(line, sizeof(line), f))
    {
        unsigned long lo = 0, hi = 0;
        char perms[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s", &lo, &hi, perms) != 3)
            continue;
        int prot = 0;
        if (perms[0] == 'r')
            prot |= PROT_READ;
        if (perms[1] == 'w')
            prot |= PROT_WRITE;
        if (perms[2] == 'x')
            prot |= PROT_EXEC;
        v.push_back({lo, hi, prot});
    }
    std::fclose(f);
    return v;
}

bool InReach(uintptr_t a, uintptr_t b)
{
    const int64_t d = static_cast<int64_t>(a) - static_cast<int64_t>(b);
    return d > -kReach && d < kReach;
}

uint8_t* AllocNear(uintptr_t target, std::string& err)
{
    for (auto& p : g_pages)
    {
        if (p.used + kSlot <= kPage && InReach(reinterpret_cast<uintptr_t>(p.base), target))
        {
            uint8_t* s = p.base + p.used;
            p.used += kSlot;
            return s;
        }
    }
    
    const auto maps = ReadMaps();
    std::vector<uintptr_t> candidates;
    uintptr_t prevEnd = 0x10000;
    for (const auto& m : maps)
    {
        if (m.lo > prevEnd + kPage)
        {
            
            uintptr_t c = target < prevEnd ? prevEnd : (target >= m.lo ? m.lo - kPage : (target & ~(kPage - 1)));
            if (c >= prevEnd && c + kPage <= m.lo)
                candidates.push_back(c);
            candidates.push_back(prevEnd);
            candidates.push_back(m.lo - kPage);
        }
        if (m.hi > prevEnd)
            prevEnd = m.hi;
    }
    candidates.push_back(prevEnd);
    std::sort(candidates.begin(), candidates.end(),
              [target](uintptr_t a, uintptr_t b)
              {
                  const uint64_t da = a > target ? a - target : target - a;
                  const uint64_t db = b > target ? b - target : target - b;
                  return da < db;
              });
    for (uintptr_t c : candidates)
    {
        c &= ~(kPage - 1);
        if (!InReach(c, target) || !InReach(c + kPage, target))
            continue;
        static bool rwxRefused = false;
        void* p = MAP_FAILED;
        if (!rwxRefused)
        {
            p = ::mmap(reinterpret_cast<void*>(c), kPage, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
            if (p == MAP_FAILED && (errno == EPERM || errno == EACCES))
                rwxRefused = true;
        }
        bool split = false;
        if (p == MAP_FAILED && rwxRefused)
        {
            
            p = ::mmap(reinterpret_cast<void*>(c), kPage, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
            split = true;
        }
        if (p == MAP_FAILED)
            continue;
        if (reinterpret_cast<uintptr_t>(p) != c)
        {
            ::munmap(p, kPage);
            continue;
        }
        std::memset(p, 0xCC, kPage);
        
        g_pages.push_back({static_cast<uint8_t*>(p), split ? kPage : kSlot, split});
        return static_cast<uint8_t*>(p);
    }
    err = "no free page within +-2 GiB of the target";
    return nullptr;
}

bool Fits32(int64_t v)
{
    return v >= INT32_MIN && v <= INT32_MAX;
}

void EmitAbsJmp(std::vector<uint8_t>& o, uint64_t dest)
{
    const uint8_t j[6] = {0xFF, 0x25, 0, 0, 0, 0};
    o.insert(o.end(), j, j + 6);
    for (int k = 0; k < 8; ++k)
        o.push_back(static_cast<uint8_t>(dest >> (k * 8)));
}

bool IsPadding(const uint8_t* p, const Insn& in)
{
    if (p[0] == 0x90 || p[0] == 0xCC)
        return true;
    
    size_t k = 0;
    while (k < in.length && (p[k] == 0x66 || p[k] == 0x2E))
        ++k;
    return k + 1 < in.length && p[k] == 0x0F && p[k + 1] == 0x1F;
}

int ProtOf(const std::vector<Mapping>& maps, uintptr_t a)
{
    for (const auto& m : maps)
        if (a >= m.lo && a < m.hi)
            return m.prot;
    return -1;
}

bool WriteCode(void* where, const void* bytes, size_t n, std::string& err)
{
    const auto maps = ReadMaps();
    const uintptr_t lo = reinterpret_cast<uintptr_t>(where) & ~(kPage - 1);
    const uintptr_t hi = (reinterpret_cast<uintptr_t>(where) + n + kPage - 1) & ~(kPage - 1);
    std::vector<std::pair<uintptr_t, int>> restore;
    for (uintptr_t pg = lo; pg < hi; pg += kPage)
    {
        const int prot = ProtOf(maps, pg);
        if (prot < 0)
        {
            err = "target page is not mapped";
            return false;
        }
        restore.push_back({pg, prot});
    }
    if (::mprotect(reinterpret_cast<void*>(lo), hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC) != 0)
    {
        const int e = errno;
        std::string pokeErr;
        if (PokeMem(where, bytes, n, pokeErr))
            return true;
        if (FlipWrite(where, bytes, n, lo, hi, restore, err))
            return true;
        err = std::string("mprotect(rwx) failed: ") + std::strerror(e) + "; " + pokeErr + "; " + err;
        return false;
    }
    std::memcpy(where, bytes, n);
    __builtin___clear_cache(static_cast<char*>(where), static_cast<char*>(where) + n);
    for (const auto& [pg, prot] : restore)
        ::mprotect(reinterpret_cast<void*>(pg), kPage, prot);
    return true;
}
} 

bool write_code(void* where, const void* bytes, size_t length, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!where || !bytes || length == 0)
    {
        err = "nothing to write";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mu);
    return WriteCode(where, bytes, length, err);
}

bool install(void* target, void* detour, void** original, std::string* error)
{
    std::string local;
    std::string& err = error ? *error : local;
    if (!target || !detour)
    {
        err = "null target or detour";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mu);
    for (const auto& h : g_hooks)
        if (h.target == target)
        {
            err = "target already hooked";
            return false;
        }

    const auto* src = static_cast<const uint8_t*>(target);
    const uintptr_t t = reinterpret_cast<uintptr_t>(target);

    
    std::vector<Insn> insns;
    size_t stolen = 0;
    bool terminated = false;
    while (stolen < 5)
    {
        Insn in;
        if (!decode(src + stolen, 15, in))
        {
            char b[96];
            std::snprintf(b, sizeof(b), "undecodable instruction at +%zu (%02X %02X %02X)", stolen, src[stolen],
                          src[stolen + 1], src[stolen + 2]);
            err = b;
            return false;
        }
        if (in.branch == BranchKind::Unsupported)
        {
            err = "unsupported relative instruction in the prologue";
            return false;
        }
        if (terminated && !IsPadding(src + stolen, in))
        {
            err = "function ends before 5 bytes and is followed by code";
            return false;
        }
        insns.push_back(in);
        stolen += in.length;
        if (in.branch == BranchKind::Ret || in.branch == BranchKind::Jmp8 || in.branch == BranchKind::Jmp32)
            terminated = true;
    }

    
    {
        size_t off = 0;
        for (const auto& in : insns)
        {
            if (in.branch == BranchKind::Jcc8 || in.branch == BranchKind::Jmp8 || in.branch == BranchKind::Jcc32 ||
                in.branch == BranchKind::Jmp32 || in.branch == BranchKind::Call32)
            {
                const bool rel8 = in.branch == BranchKind::Jcc8 || in.branch == BranchKind::Jmp8;
                int64_t rel = 0;
                if (rel8)
                    rel = static_cast<int8_t>(src[off + in.relOffset]);
                else
                {
                    int32_t r32;
                    std::memcpy(&r32, src + off + in.relOffset, 4);
                    rel = r32;
                }
                const int64_t dest = static_cast<int64_t>(off + in.length) + rel;
                if (dest > 0 && dest < static_cast<int64_t>(stolen))
                {
                    err = "prologue branches back into the patched bytes";
                    return false;
                }
            }
            off += in.length;
        }
    }

    
    uint8_t* slot = AllocNear(t, err);
    if (!slot)
        return false;
    const uintptr_t relay = reinterpret_cast<uintptr_t>(slot);
    const uintptr_t tramp = relay + 16;

    std::vector<uint8_t> code;
    size_t off = 0;
    for (const auto& in : insns)
    {
        const uintptr_t here = tramp + code.size();
        const uint8_t* s = src + off;
        switch (in.branch)
        {
        case BranchKind::None:
        case BranchKind::Ret:
        {
            const size_t start = code.size();
            code.insert(code.end(), s, s + in.length);
            if (in.ripRelative)
            {
                int32_t d;
                std::memcpy(&d, s + in.dispOffset, 4);
                const int64_t absTarget = static_cast<int64_t>(t + off + in.length) + d;
                const int64_t nd = absTarget - static_cast<int64_t>(here + in.length);
                if (!Fits32(nd))
                {
                    err = "RIP-relative operand out of reach from the trampoline";
                    return false;
                }
                const int32_t nd32 = static_cast<int32_t>(nd);
                std::memcpy(code.data() + start + in.dispOffset, &nd32, 4);
            }
            break;
        }
        default:
        {
            const bool rel8 = in.branch == BranchKind::Jcc8 || in.branch == BranchKind::Jmp8;
            int64_t rel;
            if (rel8)
                rel = static_cast<int8_t>(s[in.relOffset]);
            else
            {
                int32_t r32;
                std::memcpy(&r32, s + in.relOffset, 4);
                rel = r32;
            }
            const uint64_t dest = static_cast<uint64_t>(static_cast<int64_t>(t + off + in.length) + rel);
            if (in.branch == BranchKind::Jcc8 || in.branch == BranchKind::Jcc32)
            {
                const int64_t r = static_cast<int64_t>(dest) - static_cast<int64_t>(here + 6);
                if (Fits32(r))
                {
                    code.push_back(0x0F);
                    code.push_back(static_cast<uint8_t>(0x80 | in.jccCondition));
                    const int32_t r32 = static_cast<int32_t>(r);
                    code.insert(code.end(), reinterpret_cast<const uint8_t*>(&r32),
                                reinterpret_cast<const uint8_t*>(&r32) + 4);
                }
                else
                {
                    code.push_back(static_cast<uint8_t>(0x70 | (in.jccCondition ^ 1))); 
                    code.push_back(14);
                    EmitAbsJmp(code, dest);
                }
            }
            else if (in.branch == BranchKind::Jmp8 || in.branch == BranchKind::Jmp32)
            {
                const int64_t r = static_cast<int64_t>(dest) - static_cast<int64_t>(here + 5);
                if (Fits32(r))
                {
                    code.push_back(0xE9);
                    const int32_t r32 = static_cast<int32_t>(r);
                    code.insert(code.end(), reinterpret_cast<const uint8_t*>(&r32),
                                reinterpret_cast<const uint8_t*>(&r32) + 4);
                }
                else
                    EmitAbsJmp(code, dest);
            }
            else 
            {
                const int64_t r = static_cast<int64_t>(dest) - static_cast<int64_t>(here + 5);
                if (Fits32(r))
                {
                    code.push_back(0xE8);
                    const int32_t r32 = static_cast<int32_t>(r);
                    code.insert(code.end(), reinterpret_cast<const uint8_t*>(&r32),
                                reinterpret_cast<const uint8_t*>(&r32) + 4);
                }
                else
                {
                    
                    const uint8_t c[8] = {0xFF, 0x15, 0x02, 0, 0, 0, 0xEB, 0x08};
                    code.insert(code.end(), c, c + 8);
                    for (int k = 0; k < 8; ++k)
                        code.push_back(static_cast<uint8_t>(dest >> (k * 8)));
                }
            }
            break;
        }
        }
        off += in.length;
    }
    if (!terminated)
    {
        const uintptr_t here = tramp + code.size();
        const int64_t r = static_cast<int64_t>(t + stolen) - static_cast<int64_t>(here + 5);
        if (Fits32(r))
        {
            code.push_back(0xE9);
            const int32_t r32 = static_cast<int32_t>(r);
            code.insert(code.end(), reinterpret_cast<const uint8_t*>(&r32), reinterpret_cast<const uint8_t*>(&r32) + 4);
        }
        else
            EmitAbsJmp(code, t + stolen);
    }
    if (code.size() + 16 > kSlot)
    {
        err = "relocated prologue does not fit the trampoline slot";
        return false;
    }

    
    std::vector<uint8_t> relayBytes;
    EmitAbsJmp(relayBytes, reinterpret_cast<uint64_t>(detour));
    {
        std::vector<uint8_t> slotBytes(16 + code.size(), 0xCC);
        std::memcpy(slotBytes.data(), relayBytes.data(), relayBytes.size());
        std::memcpy(slotBytes.data() + 16, code.data(), code.size());
        bool splitPage = false;
        uint8_t* pageBase = nullptr;
        for (const auto& pg : g_pages)
            if (slot >= pg.base && slot < pg.base + kPage)
            {
                splitPage = pg.poke;
                pageBase = pg.base;
            }
        std::memcpy(slot, slotBytes.data(), slotBytes.size());
        __builtin___clear_cache(reinterpret_cast<char*>(slot), reinterpret_cast<char*>(slot) + kSlot);
        if (splitPage && ::mprotect(pageBase, kPage, PROT_READ | PROT_EXEC) != 0)
        {
            err = std::string("sealing trampoline page RX failed: ") + std::strerror(errno);
            return false;
        }
    }

    
    if (original)
        __atomic_store_n(original, reinterpret_cast<void*>(tramp), __ATOMIC_RELEASE);

    
    uint8_t patch[32];
    std::memset(patch, 0xCC, sizeof(patch));
    patch[0] = 0xE9;
    const int32_t toRelay = static_cast<int32_t>(static_cast<int64_t>(relay) - static_cast<int64_t>(t + 5));
    std::memcpy(patch + 1, &toRelay, 4);

    Installed rec{};
    rec.target = target;
    rec.slot = slot;
    rec.stolen = stolen;
    std::memcpy(rec.saved, src, stolen);
    if (!WriteCode(target, patch, stolen, err))
    {
        if (original)
            *original = nullptr;
        return false;
    }
    g_hooks.push_back(rec);
    return true;
}

bool remove(void* target)
{
    std::lock_guard<std::mutex> lock(g_mu);
    for (auto it = g_hooks.begin(); it != g_hooks.end(); ++it)
    {
        if (it->target != target)
            continue;
        std::string err;
        if (!WriteCode(target, it->saved, it->stolen, err))
            return false;
        
        g_hooks.erase(it);
        return true;
    }
    return false;
}
} 
