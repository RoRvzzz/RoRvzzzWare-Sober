

#pragma once

#include "IXSelectInterrupt.h"
#include <cstdint>
#include <mutex>
#include <string>
#include <deque>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ix
{
    class SelectInterruptEvent final : public SelectInterrupt
    {
    public:
        SelectInterruptEvent();
        virtual ~SelectInterruptEvent();

        bool init(std::string&  ) final;

        bool notify(uint64_t value) final;
        bool clear() final;
        uint64_t read() final;
        void* getEvent() const final;
    private:
        
        std::deque<uint64_t> _values;
        std::mutex _valuesMutex;
#ifdef _WIN32
        
        HANDLE _event;
#endif
    };
} 
