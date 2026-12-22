

#include "IXExponentialBackoff.h"

#include <cmath>

namespace ix
{
    uint32_t calculateRetryWaitMilliseconds(uint32_t retryCount,
                                            uint32_t maxWaitBetweenReconnectionRetries,
                                            uint32_t minWaitBetweenReconnectionRetries)
    {
        
        
        const uint32_t maxRetryCountWithoutOverflow = 26;

        uint32_t waitTime = 0;
        if (retryCount < maxRetryCountWithoutOverflow)
        {
            waitTime = std::pow(2, retryCount) * 100;
        }

        if (waitTime < minWaitBetweenReconnectionRetries)
        {
            waitTime = minWaitBetweenReconnectionRetries;
        }

        if (waitTime > maxWaitBetweenReconnectionRetries)
        {
            waitTime = maxWaitBetweenReconnectionRetries;
        }

        if (retryCount >= maxRetryCountWithoutOverflow)
        {
            waitTime = maxWaitBetweenReconnectionRetries;
        }

        return waitTime;
    }
} 
