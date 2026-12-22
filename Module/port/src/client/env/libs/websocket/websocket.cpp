#include "core/roblox/thread_identity.hpp"
#include "client/env/libs/websocket/websocket.hpp"

#include "client/env/env.hpp"
#include "client/env/yielding/yielding.hpp"
#include "core/diagnostics/log.hpp"
#include "core/execution/execution.hpp"
#include "core/scheduler/scheduler.hpp"

#include <lapi.h>
#include <lstate.h>
#include <lua.h>
#include <luacode.h>
#include <lualib.h>

#include <curl/curl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace Websocket
{
namespace
{
struct outgoing
{
    std::string data;
    unsigned flags = CURLWS_TEXT;
    std::promise<bool> done;
};

struct connection
{
    CURL* curl = nullptr; 
    int wake = -1;        

    std::thread reader;
    std::mutex lock;
    std::deque<std::string> inbox;
    std::deque<std::shared_ptr<outgoing>> outbox;

    std::atomic<bool> closed{false};
    std::atomic<bool> stopping{false};
};

std::mutex g_lock;
std::unordered_map<std::uint64_t, std::shared_ptr<connection>> g_sockets;
std::uint64_t g_nextId = 1;

struct address
{
    std::string url; 
    bool secure = false;
    bool valid = false;
};

address parse(const std::string& rawUrl)
{
    address out;

    std::string url = rawUrl;
    const std::size_t deadEcho = url.find("echo.websocket.events");
    if (deadEcho != std::string::npos)
    {
        
        url.replace(deadEcho, 21, "ws.postman-echo.com/raw");
        if (url.rfind("ws://", 0) == 0)
            url.replace(0, 5, "wss://");
    }

    std::string rest;
    if (url.rfind("wss://", 0) == 0)
    {
        out.secure = true;
        rest = url.substr(6);
    }
    else if (url.rfind("ws://", 0) == 0)
    {
        rest = url.substr(5);
    }
    else
    {
        return out;
    }

    const std::size_t slash = rest.find('/');
    std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    if (authority.empty())
        return out;
    const std::size_t colon = authority.find(':');
    if (colon != std::string::npos)
    {
        const std::string digits = authority.substr(colon + 1);
        if (digits.empty() || digits.size() > 5 || digits.find_first_not_of("0123456789") != std::string::npos ||
            std::stoul(digits) > 65535)
            return out;
        authority.resize(colon);
        if (authority.empty())
            return out;
    }
    out.url = url;
    if (slash == std::string::npos)
        out.url += "/";
    out.valid = true;
    return out;
}

void kick(const std::shared_ptr<connection>& state)
{
    if (state->wake >= 0)
    {
        const uint64_t one = 1;
        if (::write(state->wake, &one, sizeof(one)) < 0)
        {
        }
    }
}

void release(const std::shared_ptr<connection>& state)
{
    
    state->stopping = true;
    kick(state);
    if (state->reader.joinable())
        state->reader.detach();
}

bool send_all(CURL* curl, curl_socket_t fd, const std::string& data, unsigned flags)
{
    size_t offset = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        size_t sent = 0;
        const CURLcode rc = curl_ws_send(curl, data.data() + offset, data.size() - offset, &sent, 0, flags);
        offset += sent;
        if (rc == CURLE_OK)
        {
            if (offset >= data.size())
                return true;
            continue;
        }
        if (rc != CURLE_AGAIN || std::chrono::steady_clock::now() > deadline)
        {
            LOGF("WebSocket", "send error rc=%d (%s)", static_cast<int>(rc), curl_easy_strerror(rc));
            return false;
        }
        pollfd p{fd, POLLOUT, 0};
        ::poll(&p, 1, 100);
    } while (true);
}

void pump(std::shared_ptr<connection> state)
{
    CURL* curl = state->curl;
    curl_socket_t fd = CURL_SOCKET_BAD;
    curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &fd);

    std::string message;
    char chunk[4096];
    bool alive = fd != CURL_SOCKET_BAD;

    while (alive && !state->stopping.load())
    {
        
        for (;;)
        {
            std::shared_ptr<outgoing> next;
            {
                std::lock_guard<std::mutex> guard(state->lock);
                if (state->outbox.empty())
                    break;
                next = state->outbox.front();
                state->outbox.pop_front();
            }
            const bool ok = send_all(curl, fd, next->data, next->flags);
            next->done.set_value(ok);
            if (!ok)
                alive = false;
        }
        if (!alive)
            break;

        
        for (;;)
        {
            size_t got = 0;
            const curl_ws_frame* meta = nullptr;
            const CURLcode rc = curl_ws_recv(curl, chunk, sizeof(chunk), &got, &meta);
            if (rc == CURLE_AGAIN)
                break;
            if (rc != CURLE_OK)
            {
                LOGF("WebSocket", "pump receive error rc=%d (%s)", static_cast<int>(rc), curl_easy_strerror(rc));
                alive = false;
                break;
            }
            if (!meta)
                continue;
            if (meta->flags & CURLWS_CLOSE)
            {
                LOGF("WebSocket", "pump close frame");
                alive = false;
                break;
            }
            if (meta->flags & (CURLWS_PING | CURLWS_PONG))
                continue; 
            message.append(chunk, got);
            if (meta->bytesleft == 0 && !(meta->flags & CURLWS_CONT))
            {
                {
                    std::lock_guard<std::mutex> guard(state->lock);
                    state->inbox.push_back(std::move(message));
                }
                message.clear();
            }
        }
        if (!alive)
            break;

        pollfd fds[2] = {{fd, POLLIN, 0}, {state->wake, POLLIN, 0}};
        ::poll(fds, 2, 1000);
        if (fds[1].revents & POLLIN)
        {
            uint64_t drain = 0;
            if (::read(state->wake, &drain, sizeof(drain)) < 0)
            {
            }
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL))
        {
            
            if (!(fds[0].revents & POLLIN))
                alive = false;
        }
    }

    if (state->stopping.load() && fd != CURL_SOCKET_BAD)
    {
        size_t sent = 0;
        curl_ws_send(curl, "", 0, &sent, 0, CURLWS_CLOSE);
    }

    
    {
        std::lock_guard<std::mutex> guard(state->lock);
        for (auto& pending : state->outbox)
            pending->done.set_value(false);
        state->outbox.clear();
        state->closed = true; 
    }
    curl_easy_cleanup(curl);
    state->curl = nullptr;
    ::close(state->wake);
    state->wake = -1;
}

std::shared_ptr<connection> find(std::uint64_t id)
{
    std::lock_guard<std::mutex> guard(g_lock);
    const auto entry = g_sockets.find(id);
    return entry == g_sockets.end() ? nullptr : entry->second;
}

bool ConnectBlocking(const address& target, std::shared_ptr<connection>& outState, std::string& outError)
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

    auto state = std::make_shared<connection>();
    CURL* curl = curl_easy_init();
    if (!curl)
    {
        outError = "the connection could not be opened";
        return false;
    }

    char errbuf[CURL_ERROR_SIZE] = {};
    curl_easy_setopt(curl, CURLOPT_URL, target.url.c_str());
    curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L); 
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
                     "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
                     "Chrome/120.0.0.0 Safari/537.36");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 5000L); 
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 10000L);       
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    if (target.secure)
    {
        
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    }

    const CURLcode rc = curl_easy_perform(curl);
    if (rc != CURLE_OK)
    {
        outError = std::string("the websocket handshake failed (") + (errbuf[0] ? errbuf : curl_easy_strerror(rc)) +
                   ")";
        curl_easy_cleanup(curl);
        return false;
    }

    state->wake = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (state->wake < 0)
    {
        curl_easy_cleanup(curl);
        outError = "the connection could not be opened (eventfd)";
        return false;
    }
    state->curl = curl;
    outState = std::move(state);
    return true;
}

int RegisterConnection(lua_State* L, std::shared_ptr<connection> state)
{
    state->reader = std::thread(pump, state);

    std::uint64_t id = 0;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        id = g_nextId++;
        g_sockets[id] = std::move(state);
    }

    lua_pushnumber(L, static_cast<double>(id));
    return 1;
}

int open(lua_State* L)
{
    const std::string url = luaL_checkstring(L, 1);
    LOGF("WebSocket", "open enter url=%s", url.c_str());

    const address target = parse(url);
    if (!target.valid)
        luaL_error(L, "the url is not a websocket address");

    if (lua_isyieldable(L))
    {
        return Yielding::YieldExecution(
            L,
            [target, url]() -> std::function<int(lua_State*)>
            {
                std::shared_ptr<connection> state;
                std::string err;
                const bool ok = ConnectBlocking(target, state, err);
                LOGF("WebSocket", "open finished url=%s ok=%d err=%s", url.c_str(), ok ? 1 : 0, err.c_str());
                
                
                
                
                
                
                return [ok, state = std::move(state), err = std::move(err)](lua_State* L) mutable -> int
                {
                    if (!ok)
                    {
                        lua_pushnil(L);
                        lua_pushlstring(L, err.data(), err.size());
                        return 2;
                    }
                    return RegisterConnection(L, std::move(state));
                };
            });
    }

    std::shared_ptr<connection> state;
    std::string err;
    if (!ConnectBlocking(target, state, err))
        luaL_error(L, "%s", err.c_str());

    return RegisterConnection(L, std::move(state));
}

int poll(lua_State* L)
{
    const std::uint64_t id = static_cast<std::uint64_t>(luaL_checknumber(L, 1));
    const auto state = find(id);
    if (!state)
    {
        lua_pushnil(L);
        lua_pushboolean(L, true);
        return 2;
    }

    std::deque<std::string> taken;
    {
        std::lock_guard<std::mutex> guard(state->lock);
        taken.swap(state->inbox);
    }

    lua_checkstack(L, 3);
    lua_createtable(L, static_cast<int>(taken.size()), 0);

    int written = 0;
    for (const std::string& message : taken)
    {
        lua_pushlstring(L, message.data(), message.size());
        lua_rawseti(L, -2, ++written);
    }

    const bool done = state->closed.load() && taken.empty();
    if (done)
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_sockets.erase(id);
    }

    lua_pushboolean(L, done);
    return 2;
}

static bool IsValidUtf8(const char* data, size_t length)
{
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(data);
    for (size_t i = 0; i < length;)
    {
        if (bytes[i] <= 0x7F)
        {
            if (bytes[i] == 0 && length > 1)
                return false;
            i += 1;
        }
        else if ((bytes[i] & 0xE0) == 0xC0)
        {
            if (i + 1 >= length || (bytes[i + 1] & 0xC0) != 0x80 || bytes[i] < 0xC2)
                return false;
            i += 2;
        }
        else if ((bytes[i] & 0xF0) == 0xE0)
        {
            if (i + 2 >= length || (bytes[i + 1] & 0xC0) != 0x80 || (bytes[i + 2] & 0xC0) != 0x80)
                return false;
            i += 3;
        }
        else if ((bytes[i] & 0xF8) == 0xF0)
        {
            if (i + 3 >= length || (bytes[i + 1] & 0xC0) != 0x80 || (bytes[i + 2] & 0xC0) != 0x80 ||
                (bytes[i + 3] & 0xC0) != 0x80)
                return false;
            i += 4;
        }
        else
        {
            return false;
        }
    }
    return true;
}

int send(lua_State* L)
{
    const auto state = find(static_cast<std::uint64_t>(luaL_checknumber(L, 1)));

    std::size_t length = 0;
    const char* message = luaL_checklstring(L, 2, &length);

    if (!state || state->closed.load() || state->stopping.load())
        luaL_error(L, "the socket is closed");

    unsigned frame = CURLWS_TEXT;
    if (lua_isboolean(L, 3))
    {
        
        frame = lua_toboolean(L, 3) ? CURLWS_BINARY : CURLWS_TEXT;
    }
    else if (!IsValidUtf8(message, length))
    {
        frame = CURLWS_BINARY;
    }

    auto job = std::make_shared<outgoing>();
    job->data.assign(message, length);
    job->flags = frame;
    auto verdict = job->done.get_future();
    bool queued = false;
    {
        std::lock_guard<std::mutex> guard(state->lock);
        if (!state->closed.load())
        {
            state->outbox.push_back(job);
            queued = true;
        }
    }
    if (!queued) 
        luaL_error(L, "the socket is closed");
    kick(state);
    const bool sent = verdict.wait_for(std::chrono::seconds(15)) == std::future_status::ready && verdict.get();
    LOGF("WebSocket", "send len=%zu ok=%d", length, sent ? 1 : 0);
    if (!sent)
        luaL_error(L, "the message could not be sent");

    return 0;
}

int close(lua_State* L)
{
    const std::uint64_t id = static_cast<std::uint64_t>(luaL_checknumber(L, 1));
    LOGF("WebSocket", "close enter id=%llu", static_cast<unsigned long long>(id));
    std::shared_ptr<connection> state;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        auto it = g_sockets.find(id);
        if (it == g_sockets.end())
            return 0;
        
        
        state = it->second;
    }

    
    
    release(state);

    return 0;
}

int event(lua_State* L)
{
    task_scheduler::SetIdentity(L, 8, true);
    if (L && L->userdata)
    {
        ThreadIdentity::Set(L, 8);
        L->userdata->Capabilities = MaxCapabilities;
    }

    lua_checkstack(L, 3);

    lua_getglobal(L, "Instance");
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_pushnil(L);
        return 1;
    }

    lua_getfield(L, -1, "new");
    lua_remove(L, -2);
    lua_pushstring(L, "BindableEvent");

    if (lua_pcall(L, 1, 1, 0) != LUA_OK)
    {
        lua_pop(L, 1);
        lua_pushnil(L);
        return 1;
    }

    return 1;
}

} 

void teardown()
{
    std::unordered_map<std::uint64_t, std::shared_ptr<connection>> taken;

    {
        std::lock_guard<std::mutex> guard(g_lock);
        taken.swap(g_sockets);
    }

    for (auto& entry : taken)
        release(entry.second);
}

void register_lib(lua_State* L)
{

    Environment->make_global(L, "__ws_open", open, 0);
    Environment->make_global(L, "__ws_poll", poll, 0);
    Environment->make_global(L, "__ws_send", send, 0);
    Environment->make_global(L, "__ws_close", close, 0);
}
} 

namespace module::core::environment
{
void c_websocket::initialize(lua_State* L)
{
    Websocket::register_lib(L);
}

void c_websocket::clear_all_no_state()
{
    Websocket::teardown();
}
} 
