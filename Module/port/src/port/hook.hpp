#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sober::port::hook
{
enum class BranchKind : uint8_t
{
    None,
    Jcc8,
    Jcc32,
    Jmp8,
    Jmp32,
    Call32,
    Ret,
    Unsupported 
};

struct Insn
{
    uint8_t length = 0;
    bool ripRelative = false;   
    uint8_t dispOffset = 0;     
    BranchKind branch = BranchKind::None;
    uint8_t relOffset = 0;      
    uint8_t jccCondition = 0;   
};

bool decode(const uint8_t* code, size_t avail, Insn& out);

bool install(void* target, void* detour, void** original, std::string* error = nullptr);

bool write_code(void* where, const void* bytes, size_t length, std::string* error = nullptr);
bool remove(void* target);
} 
