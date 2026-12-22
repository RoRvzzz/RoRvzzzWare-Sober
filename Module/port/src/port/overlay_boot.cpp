#include "port/overlay_boot.hpp"

#include "port/vk_overlay.hpp"
#include "port/wl_clipboard.hpp"
#include "port/wl_input.hpp"

#include <cstdlib>

namespace sober::port
{
BootReport boot_platform_backends()
{
    BootReport r;
    
    r.layer = vk_overlay::install_layer_self(&r.layerError);
    if (const char* off = std::getenv("ORION_NO_INPUT"); off && off[0] == '1')
        r.inputError = "disabled by ORION_NO_INPUT=1";
    else if ((r.input = wl_input::init(&r.inputError)))
        wl_clipboard::start();
    return r;
}
} 
