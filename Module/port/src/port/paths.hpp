#pragma once

#include <string>

namespace sober::port
{

const std::string& data_dir();

std::string data_path(const char* name);

bool make_dirs(const std::string& path);
bool file_exists(const std::string& path);

std::string content_dir();
} 
