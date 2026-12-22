

#pragma once

#include <cstdint>
#include <string>

namespace ix
{
    
    static unsigned int const utf8_accept = 0;
    
    static unsigned int const utf8_reject = 1;

    
    static uint8_t const utf8d[] = {
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
        0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0, 
        1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
        9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9,   9, 
        7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,
        7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7,   7, 
        8,   8,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,
        2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   2,   
        0xa, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x3, 0x4, 0x3, 0x3, 
        0xb, 0x6, 0x6, 0x6, 0x5, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 0x8, 
        0x0, 0x1, 0x2, 0x3, 0x5, 0x8, 0x7, 0x1, 0x1, 0x1, 0x4, 0x6, 0x1, 0x1, 0x1, 0x1, 
        1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,
        1,   0,   1,   1,   1,   1,   1,   0,   1,   0,   1,   1,   1,   1,   1,   1, 
        1,   2,   1,   1,   1,   1,   1,   2,   1,   2,   1,   1,   1,   1,   1,   1,
        1,   1,   1,   1,   1,   1,   1,   2,   1,   1,   1,   1,   1,   1,   1,   1, 
        1,   2,   1,   1,   1,   1,   1,   1,   1,   2,   1,   1,   1,   1,   1,   1,
        1,   1,   1,   1,   1,   1,   1,   3,   1,   3,   1,   1,   1,   1,   1,   1, 
        1,   3,   1,   1,   1,   1,   1,   3,   1,   3,   1,   1,   1,   1,   1,   1,
        1,   3,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1,   1, 
    };

    
    

    inline uint32_t decodeNextByte(uint32_t* state, uint32_t* codep, uint8_t byte)
    {
        uint32_t type = utf8d[byte];

        *codep = (*state != utf8_accept) ? (byte & 0x3fu) | (*codep << 6) : (0xff >> type) & (byte);

        *state = utf8d[256 + *state * 16 + type];
        return *state;
    }

    
    class Utf8Validator
    {
    public:
        
        Utf8Validator()
            : m_state(utf8_accept)
            , m_codepoint(0)
        {
        }

        
        

        bool consume(uint8_t byte)
        {
            if (decodeNextByte(&m_state, &m_codepoint, byte) == utf8_reject)
            {
                return false;
            }
            return true;
        }

        
        

        template<typename iterator_type>
        bool decode(iterator_type begin, iterator_type end)
        {
            for (iterator_type it = begin; it != end; ++it)
            {
                unsigned int result =
                    decodeNextByte(&m_state, &m_codepoint, static_cast<uint8_t>(*it));

                if (result == utf8_reject)
                {
                    return false;
                }
            }
            return true;
        }

        
        

        bool complete()
        {
            return m_state == utf8_accept;
        }

        
        void reset()
        {
            m_state = utf8_accept;
            m_codepoint = 0;
        }

    private:
        uint32_t m_state;
        uint32_t m_codepoint;
    };

    
    

    inline bool validateUtf8(std::string const& s)
    {
        Utf8Validator v;
        if (!v.decode(s.begin(), s.end()))
        {
            return false;
        }
        return v.complete();
    }

} 
