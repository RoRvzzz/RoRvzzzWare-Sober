#pragma once

#include <string>

namespace sober::port
{
struct BootReport
{
    bool layer = false;
    bool input = false;
    std::string layerError;
    std::string inputError;
};
BootReport boot_platform_backends();
} 
