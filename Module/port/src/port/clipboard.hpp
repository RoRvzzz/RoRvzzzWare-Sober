#pragma once

#include <string>

namespace sober::port
{
bool clipboard_set(const std::string& utf8);

std::string clipboard_get();
} 
