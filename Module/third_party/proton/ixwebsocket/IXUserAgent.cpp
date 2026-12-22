

#include "IXUserAgent.h"

#include "IXWebSocketVersion.h"
#include <sstream>
#ifdef IXWEBSOCKET_USE_ZLIB
#include <zlib.h>
#endif

#if defined(_WIN32)
#define PLATFORM_NAME "windows" 
#elif defined(_WIN64)
#define PLATFORM_NAME "windows" 
#elif defined(__CYGWIN__) && !defined(_WIN32)
#define PLATFORM_NAME "windows" 
#elif defined(__ANDROID__)
#define PLATFORM_NAME "android" 
#elif defined(__linux__)
#define PLATFORM_NAME "linux" 
#elif defined(__unix__) || !defined(__APPLE__) && defined(__MACH__)
#include <sys/param.h>
#if defined(BSD)
#define PLATFORM_NAME "bsd" 
#endif
#elif defined(__hpux)
#define PLATFORM_NAME "hp-ux" 
#elif defined(_AIX)
#define PLATFORM_NAME "aix"                   
#elif defined(__APPLE__) && defined(__MACH__) 
#include <TargetConditionals.h>
#if TARGET_IPHONE_SIMULATOR == 1
#define PLATFORM_NAME "ios" 
#elif TARGET_OS_IPHONE == 1
#define PLATFORM_NAME "ios" 
#elif TARGET_OS_MAC == 1
#define PLATFORM_NAME "macos" 
#endif
#elif defined(__sun) && defined(__SVR4)
#define PLATFORM_NAME "solaris" 
#else
#define PLATFORM_NAME "unknown platform"
#endif

#ifdef IXWEBSOCKET_USE_MBED_TLS
#include <dependencies/mbedtlsversion.h>
#elif defined(IXWEBSOCKET_USE_OPEN_SSL)
#include <openssl/opensslv.h>
#endif

namespace ix
{
    std::string userAgent()
    {
        std::stringstream ss;

        
        ss << "ixwebsocket/" << IX_WEBSOCKET_VERSION;

        
        ss << " " << PLATFORM_NAME;

        
#ifdef IXWEBSOCKET_USE_TLS
#ifdef IXWEBSOCKET_USE_MBED_TLS
        ss << " ssl/mbedtls " << MBEDTLS_VERSION_STRING;
#elif defined(IXWEBSOCKET_USE_OPEN_SSL)
        ss << " ssl/OpenSSL " << OPENSSL_VERSION_TEXT;
#elif __APPLE__
        ss << " ssl/SecureTransport";
#endif
#else
        ss << " nossl";
#endif

#ifdef IXWEBSOCKET_USE_ZLIB
        
        ss << " zlib " << ZLIB_VERSION;
#endif

        return ss.str();
    }
} 
