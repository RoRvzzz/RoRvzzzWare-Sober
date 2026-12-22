#pragma once

#include <string>

namespace sober::port
{
void notify_async(std::string title, std::string body);

bool notify_sync(const std::string& title, const std::string& body, std::string* error = nullptr);
} 
