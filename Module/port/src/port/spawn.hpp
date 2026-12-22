#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

namespace sober::port
{

pid_t spawn_bound(const std::string& path, const std::vector<std::string>& args, std::string& error);

bool child_alive(pid_t pid);

void child_kill(pid_t pid, int graceMs = 500);
} 
