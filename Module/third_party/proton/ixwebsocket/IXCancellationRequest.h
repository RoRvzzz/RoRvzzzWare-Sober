

#pragma once

#include <atomic>
#include <functional>

namespace ix
{
    using CancellationRequest = std::function<bool()>;

    CancellationRequest makeCancellationRequestWithTimeout(
        int seconds, std::atomic<bool>& requestInitCancellation);
} 
