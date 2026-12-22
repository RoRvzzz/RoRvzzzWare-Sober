#pragma once

#include <link.h>

#include <string>

namespace sober::port::dl_watch
{
using Callback = void (*)(const link_map* map, void* ctx);

bool watch(const char* needle, Callback cb, void* ctx, std::string* error = nullptr);

void* find_symbol(const link_map* map, const char* name);
} 
