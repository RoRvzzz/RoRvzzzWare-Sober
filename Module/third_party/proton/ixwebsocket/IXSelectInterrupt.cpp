

#include "IXSelectInterrupt.h"

namespace ix
{
    const uint64_t SelectInterrupt::kSendRequest = 1;
    const uint64_t SelectInterrupt::kCloseRequest = 2;

    SelectInterrupt::SelectInterrupt()
    {
        ;
    }

    SelectInterrupt::~SelectInterrupt()
    {
        ;
    }

    bool SelectInterrupt::init(std::string&  )
    {
        return true;
    }

    bool SelectInterrupt::notify(uint64_t  )
    {
        return true;
    }

    uint64_t SelectInterrupt::read()
    {
        return 0;
    }

    bool SelectInterrupt::clear()
    {
        return true;
    }

    int SelectInterrupt::getFd() const
    {
        return -1;
    }

    void* SelectInterrupt::getEvent() const
    {
        return nullptr;
    }
} 
