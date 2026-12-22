

#pragma once

#include <memory>

namespace ix
{
    class SelectInterrupt;
    using SelectInterruptPtr = std::unique_ptr<SelectInterrupt>;
    SelectInterruptPtr createSelectInterrupt();
} 
