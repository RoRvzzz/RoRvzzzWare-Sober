#pragma once

#include <strings.h>

#ifndef _stricmp
#define _stricmp strcasecmp
#endif
#ifndef _strnicmp
#define _strnicmp strncasecmp
#endif
#ifndef _wcsicmp
#define _wcsicmp wcscasecmp
#endif
#ifndef _strtoi64
#define _strtoi64 strtoll
#endif
#ifndef _strtoui64
#define _strtoui64 strtoull
#endif

#include <cstdarg>
#include <cstddef>
#include <cstdio>

inline int sober_vsprintf_s(char* buf, std::size_t size, const char* fmt, std::va_list ap)
{
    if (!buf || size == 0)
        return -1;
    const int n = std::vsnprintf(buf, size, fmt, ap);
    if (n < 0 || static_cast<std::size_t>(n) >= size)
    {
        buf[0] = '\0';
        return -1;
    }
    return n;
}
inline int sprintf_s(char* buf, std::size_t size, const char* fmt, ...)
{
    std::va_list ap;
    va_start(ap, fmt);
    const int n = sober_vsprintf_s(buf, size, fmt, ap);
    va_end(ap);
    return n;
}
template <std::size_t N> inline int sprintf_s(char (&buf)[N], const char* fmt, ...)
{
    std::va_list ap;
    va_start(ap, fmt);
    const int n = sober_vsprintf_s(buf, N, fmt, ap);
    va_end(ap);
    return n;
}
