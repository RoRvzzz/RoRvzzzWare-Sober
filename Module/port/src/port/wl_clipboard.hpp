#pragma once

#include <string>

namespace sober::port::wl_clipboard
{

void start();

bool set_text(const std::string& utf8, std::string* error = nullptr);

bool get_text(std::string& out, std::string* error = nullptr);
std::string describe();

void* const* tap_listener(void* proxy, const char* cls, void* const* impl);
void on_proxy_destroy(void* proxy);
} 
