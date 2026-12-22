#include "vm/luau_bridge.hpp"

#include "offsets/luau_vm_offsets.hpp"
#include <Roblox/Offsets.hpp>

#include <Luau/BytecodeBuilder.h>
#include <Luau/BytecodeUtils.h>
#include <Luau/Compiler.h>

#include <atomic>
#include <cstdio>
#include <cstring>

extern "C" unsigned char luau_vm_op_decode[256];
extern "C" unsigned char luau_vm_op_canonical[256];
extern "C" unsigned char luau_vm_op_internal[256];

namespace sober::vm
{
namespace
{
namespace ov = sober::offsets::luau_vm;

uint8_t g_encode[256];       
uint8_t g_decode[256];       
uint8_t g_canonical[256];    
std::atomic<bool> g_bound{false};

bool is_permutation(const uint8_t (&t)[256])
{
    bool seen[256] = {};
    for (uint8_t v : t)
    {
        if (seen[v])
            return false;
        seen[v] = true;
    }
    return true;
}

class GameEncoder final : public Luau::BytecodeEncoder
{
public:
    void encode(uint32_t* data, size_t count) override
    {
        for (size_t i = 0; i < count;)
        {
            const uint8_t op = LUAU_INSN_OP(data[i]);
            data[i] = (data[i] & ~0xFFu) | g_encode[op];
            i += static_cast<size_t>(Luau::getOpLength(static_cast<LuauOpcode>(op)));
        }
    }
};

Luau::CompileOptions options()
{
    static const char* kMutableGlobals[] = {"Game", "Workspace", "game", "plugin", "script",
                                            "shared", "workspace", "_G", "_ENV", nullptr};
    Luau::CompileOptions o;
    o.optimizationLevel = 1;
    o.debugLevel = 1;
    o.mutableGlobals = kMutableGlobals;
    o.vectorLib = "Vector3";
    o.vectorCtor = "new";
    o.vectorType = "Vector3";
    return o;
}
} 

bool bind(const platform::ModuleRegion& roblox, std::string& why)
{
    g_bound = false;
    if (!platform::read_self(platform::rebase(roblox, ov::OpcodeDecode), g_decode, sizeof(g_decode)) ||
        !platform::read_self(platform::rebase(roblox, ov::OpcodeCanonical), g_canonical, sizeof(g_canonical)))
    {
        why = "opcode tables unreadable";
        return false;
    }
    if (!is_permutation(g_decode) || !is_permutation(g_canonical))
    {
        why = "opcode tables are not permutations (wrong build or RVA)";
        return false;
    }
    
    bool have[256] = {};
    for (int w = 0; w < 256; ++w)
    {
        const uint8_t c = g_canonical[g_decode[w]];
        g_encode[c] = static_cast<uint8_t>(w);
        have[c] = true;
    }
    for (int c = 0; c < LOP__COUNT; ++c)
    {
        if (!have[c])
        {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "no wire byte for opcode %d", c);
            why = buf;
            return false;
        }
    }
    
    
    std::memcpy(luau_vm_op_decode, g_decode, 256);
    std::memcpy(luau_vm_op_canonical, g_canonical, 256);
    for (int x = 0; x < 256; ++x)
        luau_vm_op_internal[g_canonical[x]] = static_cast<unsigned char>(x);
    
    Offsets::Luau::LuaD_PCall = platform::rebase(roblox, ov::LuaD_PCall);
    Offsets::Luau::F_Call = platform::rebase(roblox, ov::F_Call);
    Offsets::Luau::Lua_Resume = platform::rebase(roblox, ov::Lua_Resume);
    Offsets::Luau::GameLuaC_Step = platform::rebase(roblox, ov::LuaC_Step);
    Offsets::Luau::GameLuaC_FullGC = platform::rebase(roblox, ov::LuaC_FullGC);
    Offsets::Luau::GameSaltedInterningFlag = platform::rebase(roblox, ov::SaltedInterningFlag);
    Offsets::Luau::GameLuaD_Throw = platform::rebase(roblox, ov::LuaD_Throw);
    g_bound = true;
    return true;
}

uint8_t encode_op(uint8_t canonical)
{
    return g_bound.load(std::memory_order_acquire) ? g_encode[canonical] : canonical;
}

uint8_t decode_op(uint8_t wire)
{
    return g_bound.load(std::memory_order_acquire) ? g_canonical[g_decode[wire]] : wire;
}

bool bound()
{
    return g_bound.load();
}

std::string compile(const std::string& source)
{
    if (!g_bound)
        return std::string(1, '\0') + "luau bridge not bound";
    GameEncoder enc;
    return Luau::compile(source, options(), {}, &enc);
}

bool verify_roundtrip(const std::string& source, std::string& why)
{
    if (!g_bound)
    {
        why = "not bound";
        return false;
    }
    
    
    Luau::BytecodeBuilder plain;
    try
    {
        Luau::compileOrThrow(plain, source, options());
    }
    catch (const std::exception& e)
    {
        why = e.what();
        return false;
    }
    std::string bc = plain.getBytecode();
    if (bc.empty() || static_cast<uint8_t>(bc[0]) < ov::BytecodeVersionMin ||
        static_cast<uint8_t>(bc[0]) > ov::BytecodeVersionMax)
    {
        why = "bytecode version outside the game's accepted range";
        return false;
    }
    
    
    uint32_t stream[2 * LOP__COUNT] = {};
    size_t n = 0;
    for (int c = 0; c < LOP__COUNT; ++c)
    {
        stream[n] = static_cast<uint32_t>(c) | 0xABCD00u;
        n += static_cast<size_t>(Luau::getOpLength(static_cast<LuauOpcode>(c)));
    }
    uint32_t encoded[2 * LOP__COUNT];
    std::memcpy(encoded, stream, sizeof(stream));
    GameEncoder().encode(encoded, n);
    for (size_t i = 0; i < n;)
    {
        const uint8_t want = LUAU_INSN_OP(stream[i]);
        const uint8_t got = g_canonical[g_decode[LUAU_INSN_OP(encoded[i])]];
        if (want != got || (encoded[i] & ~0xFFu) != (stream[i] & ~0xFFu))
        {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "opcode %u decodes to %u", want, got);
            why = buf;
            return false;
        }
        i += static_cast<size_t>(Luau::getOpLength(static_cast<LuauOpcode>(want)));
    }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%d opcodes round-trip; sample bytecode %zu bytes, version %u", LOP__COUNT,
                  bc.size(), static_cast<unsigned>(static_cast<uint8_t>(bc[0])));
    why = buf;
    return true;
}
} 
