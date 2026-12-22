#include "core/communication/communication.hpp"

#include "port/paths.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>

#include "core/diagnostics/log.hpp"
#include "core/globals.hpp"
#include "core/module_info.hpp"
#include "core/roblox/security/xorstr.hpp"
#include "core/scheduler/scheduler.hpp"

#include <random>
#include <thread>

namespace
{

constexpr size_t kTokenBytes = 32;

std::string g_token;

std::string GenerateToken()
{
    static const char* const hex = "0123456789abcdef";
    std::random_device device;
    std::string token;
    token.reserve(kTokenBytes);
    for (size_t index = 0; index < kTokenBytes; ++index)
        token += hex[device() & 0xF];
    return token;
}

void WriteTokenFile(const std::string& token)
{
    
    const std::string path = ::sober::port::data_path("port.token");
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
    {
        LOGF("Communication", "Could not write token file: errno %d", errno);
        return;
    }
    ::fchmod(fd, 0600);
    size_t off = 0;
    while (off < token.size())
    {
        const ssize_t w = ::write(fd, token.data() + off, token.size() - off);
        if (w <= 0)
            break;
        off += static_cast<size_t>(w);
    }
    ::close(fd);
}

bool TokenMatches(const char* received)
{
    if (g_token.size() != kTokenBytes)
        return false;

    unsigned char difference = 0;
    for (size_t index = 0; index < kTokenBytes; ++index)
        difference |= static_cast<unsigned char>(received[index]) ^ static_cast<unsigned char>(g_token[index]);
    return difference == 0;
}
} 

bool ReadExactSocket(SOCKET Socket, void* Buffer, size_t Size)
{
    size_t Total = 0;
    char* Out = static_cast<char*>(Buffer);
    while (Total < Size)
    {
        int Received = recv(Socket, Out + Total, static_cast<int>(Size - Total), 0);
        if (Received <= 0)
            return false;

        Total += static_cast<size_t>(Received);
    }

    return true;
}

void TcpServer()
{
    WSADATA Wsa;
    if (WSAStartup(MAKEWORD(2, 2), &Wsa) != 0)
        return;

    SOCKET ListenSocket = INVALID_SOCKET;
    SOCKET ClientSocket = INVALID_SOCKET;

    addrinfo Hints{};
    addrinfo* Result = nullptr;

    Hints.ai_family = AF_INET;
    Hints.ai_socktype = SOCK_STREAM;
    Hints.ai_protocol = IPPROTO_TCP;
    Hints.ai_flags = AI_PASSIVE;

    if (getaddrinfo(ModuleInfo::CommHost, ModuleInfo::CommPort, &Hints, &Result) != 0)
    {
        WSACleanup();
        return;
    }

    ListenSocket = socket(Result->ai_family, Result->ai_socktype, Result->ai_protocol);
    if (ListenSocket == INVALID_SOCKET)
    {
        freeaddrinfo(Result);
        WSACleanup();
        return;
    }

    
    
    if (bind(ListenSocket, Result->ai_addr, static_cast<int>(Result->ai_addrlen)) == SOCKET_ERROR)
    {
        LOGF("Communication", "TCP bind failed: %d", WSAGetLastError());
        closesocket(ListenSocket);
        freeaddrinfo(Result);
        WSACleanup();
        return;
    }

    freeaddrinfo(Result);
    if (listen(ListenSocket, SOMAXCONN) == SOCKET_ERROR)
    {
        closesocket(ListenSocket);
        WSACleanup();
        return;
    }

    
    
    
    
    g_token = GenerateToken();
    WriteTokenFile(g_token);

    LOGF("Communication", "Listening on %s:%s", ModuleInfo::CommHost, ModuleInfo::CommPort);

    while (true)
    {
        ClientSocket = accept(ListenSocket, nullptr, nullptr);
        if (ClientSocket == INVALID_SOCKET)
        {
            Sleep(100);
            continue;
        }

        const timeval rcvTimeout{3, 0}; 
        setsockopt(ClientSocket, SOL_SOCKET, SO_RCVTIMEO, &rcvTimeout, sizeof(rcvTimeout));

        char ReceivedToken[kTokenBytes]{};
        if (!ReadExactSocket(ClientSocket, ReceivedToken, sizeof(ReceivedToken)) || !TokenMatches(ReceivedToken))
        {
            LOGF("Communication", "Rejected connection with a bad token");
            closesocket(ClientSocket);
            continue;
        }

        uint32_t NetLen = 0;
        if (!ReadExactSocket(ClientSocket, &NetLen, sizeof(NetLen)))
        {
            closesocket(ClientSocket);
            continue;
        }

        uint32_t ScriptLen = ntohl(NetLen);
        if (ScriptLen == 0 || ScriptLen > (8 * 1024 * 1024))
        {
            closesocket(ClientSocket);
            continue;
        }

        std::vector<char> Buffer(ScriptLen);
        if (!ReadExactSocket(ClientSocket, Buffer.data(), ScriptLen))
        {
            closesocket(ClientSocket);
            continue;
        }

        std::string Script(Buffer.data(), Buffer.size());
        task_scheduler::RequestExecution(Script);

        closesocket(ClientSocket);
    }

    closesocket(ListenSocket);
    WSACleanup();
}

void Communication::Initialize()
{
    std::thread(TcpServer).detach();
}
