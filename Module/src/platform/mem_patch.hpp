#pragma once

#include <cstddef>
#include <cstdint>

namespace sober::platform
{

bool patch(void* address, const void* bytes, size_t length);
} 
