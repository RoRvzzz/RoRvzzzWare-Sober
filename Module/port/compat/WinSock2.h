#pragma once

#include <Windows.h>

#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

typedef int SOCKET;
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define MAKEWORD(a, b) static_cast<WORD>(((a) & 0xFF) | (((b) & 0xFF) << 8))
#define SD_BOTH SHUT_RDWR
struct WSADATA
{
    WORD wVersion;
};
inline int WSAStartup(WORD, WSADATA* d)
{
    if (d)
        d->wVersion = 0x0202;
    return 0;
}
inline int WSACleanup()
{
    return 0;
}
inline int WSAGetLastError()
{
    return errno;
}
inline int closesocket(SOCKET s)
{
    return close(s);
}
