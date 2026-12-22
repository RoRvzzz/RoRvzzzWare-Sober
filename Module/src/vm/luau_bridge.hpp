#pragma once

#include "platform/rbx_module.hpp"

#include <cstdint>
#include <string>

namespace sober::vm
{

bool bind(const platform::ModuleRegion& roblox, std::string& why);
bool bound();

uint8_t encode_op(uint8_t canonical);
uint8_t decode_op(uint8_t wire);

std::string compile(const std::string& source);

bool verify_roundtrip(const std::string& source, std::string& why);
} 
