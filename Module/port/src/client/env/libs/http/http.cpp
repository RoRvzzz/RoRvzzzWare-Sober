#include "client/env/libs/http/http.hpp"

#include "client/env/libs/http/helpers/gzip.hpp"

#include "port/ossl.hpp"

#include <curl/curl.h>
#include <unistd.h>

#include "core/diagnostics/log.hpp"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

static std::string HttpLogTarget(const std::string& url)
{
    std::string t = url;
    const size_t scheme = t.find("://");
    if (scheme != std::string::npos)
        t.erase(0, scheme + 3);
    const size_t cut = t.find_first_of("?#");
    if (cut != std::string::npos)
        t.erase(cut);
    const size_t at = t.find('@'), slash = t.find('/');
    if (at != std::string::npos && (slash == std::string::npos || at < slash))
        t.erase(0, at + 1); 
    if (t.size() > 160)
        t.resize(160);
    return t;
}

namespace
{

std::mutex g_HttpPoolMutex;
std::vector<CURL*> g_HttpHandles;
constexpr size_t kMaxPooledHandles = 64;

CURL* AcquireCurl()
{
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    {
        std::lock_guard<std::mutex> lock(g_HttpPoolMutex);
        if (!g_HttpHandles.empty())
        {
            CURL* h = g_HttpHandles.back();
            g_HttpHandles.pop_back();
            curl_easy_reset(h); 
            return h;
        }
    }
    return curl_easy_init();
}

void ReleaseCurl(CURL* h)
{
    if (!h)
        return;
    std::lock_guard<std::mutex> lock(g_HttpPoolMutex);
    if (g_HttpHandles.size() < kMaxPooledHandles)
        g_HttpHandles.push_back(h);
    else
        curl_easy_cleanup(h);
}

size_t CurlBody(char* data, size_t size, size_t n, void* user)
{
    static_cast<std::string*>(user)->append(data, size * n);
    return size * n;
}

size_t CurlHeader(char* data, size_t size, size_t n, void* user)
{
    auto* headers = static_cast<httplib::Headers*>(user);
    std::string line(data, size * n);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
        line.pop_back();
    if (line.rfind("HTTP/", 0) == 0)
        headers->clear();
    else if (const size_t colon = line.find(':'); colon != std::string::npos)
    {
        size_t v = colon + 1;
        while (v < line.size() && (line[v] == ' ' || line[v] == '\t'))
            ++v;
        headers->emplace(line.substr(0, colon), line.substr(v));
    }
    return size * n;
}

bool IsLuarmorUrl(const std::string& url)
{
    const auto p = module::core::environment::c_http::parse_url(url);
    if (p.host.empty())
        return false;
    std::string host = p.host;
    std::transform(host.begin(), host.end(), host.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    constexpr std::string_view kDomain = "luarmor.net";
    constexpr std::string_view kSubdomain = ".luarmor.net";
    if (host == kDomain)
        return true;
    return host.size() > kSubdomain.size() &&
           host.compare(host.size() - kSubdomain.size(), kSubdomain.size(), kSubdomain) == 0;
}
} 

int module::core::environment::c_http::funcnameinc = 0;

bool module::core::environment::c_http::is_url_blocked(const std::string& url)
{
    std::string lower = url;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
    for (const auto& domain : blocked_domains)
        if (lower.find(domain) != std::string::npos)
            return true;
    return false;
}

std::string module::core::environment::c_http::get_hwid()
{
    
    
    static const std::string cached = []() -> std::string
    {
        std::string material;
        for (const char* path : {"/etc/machine-id", "/var/lib/dbus/machine-id"})
        {
            if (FILE* f = std::fopen(path, "rb"))
            {
                char buf[128]{};
                const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
                std::fclose(f);
                for (size_t i = 0; i < n; ++i)
                    if (std::isxdigit(static_cast<unsigned char>(buf[i])))
                        material.push_back(buf[i]);
                if (!material.empty())
                    break;
            }
        }
        if (material.empty())
            material = ("fallback");

        char host[256]{};
        if (::gethostname(host, sizeof(host) - 1) == 0)
            material += host;

        std::string digest;
        if (!sober::port::ossl::digest("sha256", material.data(), material.size(), digest))
            return material;

        std::string result(digest.size() * 2, '\0');
        for (size_t i = 0; i < digest.size(); i++)
            std::snprintf(&result[i * 2], 3, ("%02x"), static_cast<unsigned char>(digest[i]));
        return result;
    }();
    return cached;
}

module::core::environment::parsed_url_t module::core::environment::c_http::parse_url(const std::string& url)
{
    parsed_url_t p{};

    size_t scheme_end = url.find(("://"));
    if (scheme_end == std::string::npos)
        return p;

    p.scheme = url.substr(0, scheme_end);
    std::transform(p.scheme.begin(), p.scheme.end(), p.scheme.begin(), ::tolower);

    size_t host_start = scheme_end + 3;
    size_t path_start = url.find('/', host_start);
    std::string host_port;

    if (path_start == std::string::npos)
    {
        host_port = url.substr(host_start);
        p.path = ("/");
    }
    else
    {
        host_port = url.substr(host_start, path_start - host_start);
        p.path = url.substr(path_start);
    }

    size_t colon = host_port.find(':');
    if (colon != std::string::npos)
    {
        p.host = host_port.substr(0, colon);
        p.port = std::stoi(host_port.substr(colon + 1));
    }
    else
    {
        p.host = host_port;
        p.port = (p.scheme == ("https")) ? 443 : 80;
    }

    return p;
}

module::core::environment::http_result_t module::core::environment::c_http::do_request(request_method_t method,
                                                                                       const std::string& url,
                                                                                       const httplib::Headers& headers,
                                                                                       const std::string& body,
                                                                                       const std::string& content_type)
{
    http_result_t result{};

    parsed_url_t p = parse_url(url);
    if (p.host.empty())
    {
        result.error = ("invalid url");
        return result;
    }

    std::string scheme_host = p.scheme + ("://") + p.host + (":") + std::to_string(p.port);
    std::string ct = content_type.empty() ? ("application/octet-stream") : content_type;

    const auto startTime = std::chrono::steady_clock::now();
    try
    {
        httplib::Headers reqHeaders = headers;
        bool hasAcceptEncoding = false;
        for (const auto& h : reqHeaders)
        {
            if (_stricmp(h.first.c_str(), "Accept-Encoding") == 0)
            {
                hasAcceptEncoding = true;
                break;
            }
        }
        if (!hasAcceptEncoding)
            reqHeaders.insert({"Accept-Encoding", "gzip"});

        bool hasContentType = false;
        for (const auto& h : reqHeaders)
            if (_stricmp(h.first.c_str(), "Content-Type") == 0)
                hasContentType = true;

        CURL* h = AcquireCurl();
        if (!h)
        {
            result.error = "request failed: curl_easy_init";
            return result;
        }
        curl_slist* list = nullptr;
        for (const auto& hv : reqHeaders)
            list = curl_slist_append(list, (hv.first + ": " + hv.second).c_str());
        const bool sendsBody = method == H_POST || method == H_PUT || method == H_DELETE || method == H_PATCH;
        if (sendsBody && !hasContentType)
            list = curl_slist_append(list, ("Content-Type: " + ct).c_str());
        list = curl_slist_append(list, "Expect:"); 

        std::string respBody;
        httplib::Headers respHeaders;
        curl_easy_setopt(h, CURLOPT_URL, url.c_str());
        curl_easy_setopt(h, CURLOPT_HTTPHEADER, list);
        curl_easy_setopt(h, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
        curl_easy_setopt(h, CURLOPT_TCP_NODELAY, 1L);
        curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(h, CURLOPT_MAXREDIRS, 10L);
        curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
        curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, 30000L);
        curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L); 
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, &CurlBody);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &respBody);
        curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, &CurlHeader);
        curl_easy_setopt(h, CURLOPT_HEADERDATA, &respHeaders);
        switch (method)
        {
        case H_GET:
            curl_easy_setopt(h, CURLOPT_HTTPGET, 1L);
            break;
        case H_HEAD:
            curl_easy_setopt(h, CURLOPT_NOBODY, 1L);
            break;
        case H_POST:
            curl_easy_setopt(h, CURLOPT_POST, 1L);
            break;
        case H_PUT:
            curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "PUT");
            break;
        case H_DELETE:
            curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "DELETE");
            break;
        case H_OPTIONS:
            curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "OPTIONS");
            break;
        case H_PATCH:
            curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, "PATCH");
            break;
        default:
            break;
        }
        if (sendsBody)
        {
            curl_easy_setopt(h, CURLOPT_POSTFIELDS, body.data());
            curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
        }
        const CURLcode rc = curl_easy_perform(h);
        long status = 0;
        curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
        curl_slist_free_all(list);
        ReleaseCurl(h);

        if (rc != CURLE_OK)
        {
            result.error = std::string("request failed: ") + curl_easy_strerror(rc);
            LOGF("Http", "%s -> %s", HttpLogTarget(url).c_str(), result.error.c_str());
            return result;
        }

        result.success = true;
        result.status_code = static_cast<int>(status);
        result.body = std::move(respBody);
        result.headers = std::move(respHeaders);

        
        auto enc = result.headers.find("Content-Encoding");
        const bool gzipEncoded = enc != result.headers.end() && enc->second == "gzip";
        if (gzipEncoded || Gzip::LooksGzipped(result.body))
        {
            std::string decoded;
            if (Gzip::Decompress(result.body, decoded))
                result.body = std::move(decoded);
        }
    }
    catch (const std::exception& ex)
    {
        result.error = std::string(("request failed: ")) + ex.what();
    }
    catch (...)
    {
        result.error = ("request failed: unknown exception");
    }

    const auto elapsedMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startTime).count();
    if (result.success)
        LOGF("Http", "%s -> status %d, %zu bytes, %lld ms", HttpLogTarget(url).c_str(), result.status_code,
             result.body.size(), static_cast<long long>(elapsedMs));
    else if (!result.error.empty() && result.error.rfind("request failed: ", 0) == 0 && elapsedMs >= 0)
        ; 
    if (elapsedMs >= 80)
        LOG_TRACE("Perf", "HTTP %s took %lldms (status=%d)", url.c_str(), static_cast<long long>(elapsedMs),
                  result.status_code);

    return result;
}

std::string module::core::environment::c_http::get_status_phrase(int code)
{
    switch (code)
    {
    case 100:
        return ("Continue");
    case 101:
        return ("Switching Protocols");
    case 102:
        return ("Processing");
    case 103:
        return ("Early Hints");
    case 200:
        return ("OK");
    case 201:
        return ("Created");
    case 202:
        return ("Accepted");
    case 203:
        return ("Non-Authoritative Information");
    case 204:
        return ("No Content");
    case 205:
        return ("Reset Content");
    case 206:
        return ("Partial Content");
    case 207:
        return ("Multi-Status");
    case 208:
        return ("Already Reported");
    case 226:
        return ("IM Used");
    case 300:
        return ("Multiple Choices");
    case 301:
        return ("Moved Permanently");
    case 302:
        return ("Found");
    case 303:
        return ("See Other");
    case 304:
        return ("Not Modified");
    case 305:
        return ("Use Proxy");
    case 307:
        return ("Temporary Redirect");
    case 308:
        return ("Permanent Redirect");
    case 400:
        return ("Bad Request");
    case 401:
        return ("Unauthorized");
    case 402:
        return ("Payment Required");
    case 403:
        return ("Forbidden");
    case 404:
        return ("Not Found");
    case 405:
        return ("Method Not Allowed");
    case 406:
        return ("Not Acceptable");
    case 407:
        return ("Proxy Authentication Required");
    case 408:
        return ("Request Timeout");
    case 409:
        return ("Conflict");
    case 410:
        return ("Gone");
    case 411:
        return ("Length Required");
    case 412:
        return ("Precondition Failed");
    case 413:
        return ("Payload Too Large");
    case 414:
        return ("URI Too Long");
    case 415:
        return ("Unsupported Media Type");
    case 416:
        return ("Range Not Satisfiable");
    case 417:
        return ("Expectation Failed");
    case 418:
        return ("I'm a teapot");
    case 422:
        return ("Unprocessable Entity");
    case 423:
        return ("Locked");
    case 424:
        return ("Failed Dependency");
    case 426:
        return ("Upgrade Required");
    case 428:
        return ("Precondition Required");
    case 429:
        return ("Too Many Requests");
    case 431:
        return ("Request Header Fields Too Large");
    case 451:
        return ("Unavailable For Legal Reasons");
    case 500:
        return ("Internal Server Error");
    case 501:
        return ("Not Implemented");
    case 502:
        return ("Bad Gateway");
    case 503:
        return ("Service Unavailable");
    case 504:
        return ("Gateway Time-out");
    case 505:
        return ("HTTP Version Not Supported");
    case 506:
        return ("Variant Also Negotiates");
    case 507:
        return ("Insufficient Storage");
    case 508:
        return ("Loop Detected");
    case 510:
        return ("Not Extended");
    case 511:
        return ("Network Authentication Required");
    default:
        return std::string();
    }
}

static void read_game_ids(lua_State* L, std::string& job_id, std::string& place_id)
{
    lua_getglobal(L, ("game"));
    if (!lua_isnil(L, -1) && (lua_isuserdata(L, -1) || lua_istable(L, -1)))
    {
        lua_getfield(L, -1, ("JobId"));
        if (lua_isstring(L, -1))
            job_id = lua_tostring(L, -1);
        lua_pop(L, 1);

        if (job_id.empty())
        {
            lua_getfield(L, -1, ("GameId"));
            if (lua_isnumber(L, -1))
                job_id = std::to_string(static_cast<uint64_t>(lua_tonumber(L, -1)));
            else if (lua_isstring(L, -1))
                job_id = lua_tostring(L, -1);
            lua_pop(L, 1);
        }

        lua_getfield(L, -1, ("PlaceId"));
        if (lua_isnumber(L, -1))
            place_id = std::to_string(static_cast<uint64_t>(lua_tonumber(L, -1)));
        else if (lua_isstring(L, -1))
            place_id = lua_tostring(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

static std::mutex httpCacheMutex;
static std::unordered_map<std::string, std::string> httpCache;

static bool http_cache_lookup(const std::string& url, std::string& out)
{
    std::lock_guard<std::mutex> lock(httpCacheMutex);
    auto it = httpCache.find(url);
    if (it == httpCache.end())
        return false;

    out = it->second;
    return true;
}

static void http_cache_store(const std::string& url, const std::string& body)
{
    std::lock_guard<std::mutex> lock(httpCacheMutex);
    if (httpCache.size() > 64)
        httpCache.clear();

    httpCache[url] = body;
}

static char kHttpErrorMarker = 0;

void module::core::environment::c_http::check_http_error(lua_State* L, int)
{
    const int top = lua_gettop(L);
    if (top >= 2 && lua_islightuserdata(L, top - 1) && lua_touserdata(L, top - 1) == &kHttpErrorMarker)
    {
        const char* err = lua_tostring(L, top);
        luaL_error(L, ("%s"), err ? err : ("HttpGet failed"));
    }
}

int module::core::environment::c_http::http_get_cont(lua_State* L, int status)
{
    check_http_error(L, status);
    return lua_gettop(L) >= 1 ? 1 : 0;
}

inline int module::core::environment::c_http::http_get(lua_State* L)
{
    std::string url;

    if (!lua_isstring(L, 1))
    {
        luaL_checkstring(L, 2);
        url = lua_tostring(L, 2);
    }
    else
    {
        url = lua_tostring(L, 1);
    }

    const int urlIndex = lua_isstring(L, 1) ? 1 : 2;
    if (url.find(("http://")) != 0 && url.find(("https://")) != 0)
    {
        luaL_argerror(L, urlIndex, ("invalid protocol (expected 'http' or 'https')"));
        return 0;
    }

    if (is_url_blocked(url))
    {
        luaL_error(L, ("url is blocked"));
        return 0;
    }

    const bool noCache = lua_toboolean(L, urlIndex + 1) != 0;
    const bool isDebuncUrl = url.find(("debunc=")) != std::string::npos;
    const bool useCacheLookup = !noCache && (isDebuncUrl || lua_isboolean(L, urlIndex + 1));
    if (useCacheLookup)
    {
        std::string cached;
        if (http_cache_lookup(url, cached))
        {
            lua_pushlstring(L, cached.data(), cached.size());
            return 1;
        }
    }

    std::string game_id;
    std::string place_id;
    read_game_ids(L, game_id, place_id);

    std::string hwid = get_hwid();

    using Json = nlohmann::json;
    httplib::Headers headers;
    Json session_id_json;

    session_id_json[("GameId")] = game_id;
    session_id_json[("PlaceId")] = place_id;

    const bool luarmorTarget = IsLuarmorUrl(url);
    headers.insert({("User-Agent"), ("Roblox/WinInet")});
    headers.insert({("Roblox-Session-Id"), session_id_json.dump()});
    headers.insert({("Roblox-Place-Id"), place_id});
    headers.insert({("Roblox-Game-Id"), game_id});
    headers.insert({("Exploit-Identifier"), luarmorTarget ? ("Seliware") : ModuleInfo::ExecutorName});
    headers.insert({("Exploit-Guid"), hwid});
    headers.insert({("Fingerprint"), hwid});
    if (luarmorTarget)
    {
        headers.insert({("Seliware-Fingerprint"), hwid});
        headers.insert({("Seliware-User-Identifier"), hwid});
    }
    else
    {
        headers.insert({ModuleInfo::FingerprintHeader, hwid});
        headers.insert({ModuleInfo::UserIdentifierHeader, hwid});
    }
    headers.insert({("Accept"), ("*/*")});

    return Yielding::YieldExecution(
        L,
        [url, headers, noCache]() -> std::function<int(lua_State*)>
        {
            LOG_TRACE("HTTP", "GET started: url=%s", url.c_str());
            auto result = std::make_shared<http_result_t>(do_request(H_GET, url, headers, ""));
            LOG_TRACE("HTTP", "GET finished: url=%s status=%d bytes=%zu error=%s", url.c_str(), result->status_code,
                      result->body.size(), result->error.c_str());

            return [result, url, noCache](lua_State* L) -> int
            {
                
                
                
                if (!result->success)
                {
                    lua_pushlightuserdata(L, &kHttpErrorMarker);
                    lua_pushstring(L, result->error.empty() ? ("request failed") : result->error.c_str());
                    return 2;
                }

                if (result->status_code < 200 || result->status_code >= 300)
                {
                    lua_pushlightuserdata(L, &kHttpErrorMarker);
                    lua_pushfstring(L, ("HTTP %d"), result->status_code);
                    return 2;
                }

                if (!noCache)
                    http_cache_store(url, result->body);

                lua_pushlstring(L, result->body.data(), result->body.size());
                return 1;
            };
        });
}

inline int module::core::environment::c_http::request(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TTABLE);

    lua_getfield(L, 1, ("Url"));
    if (!lua_isstring(L, -1))
        luaL_error(L, ("missing or invalid 'Url'"));

    std::string url = lua_tostring(L, -1);
    lua_pop(L, 1);

    if (url.find(("http://")) != 0 && url.find(("https://")) != 0)
    {
        luaL_error(L, ("invalid protocol (expected 'http' or 'https')"));
        return 0;
    }

    if (is_url_blocked(url))
    {
        luaL_error(L, ("url is blocked"));
        return 0;
    }

    auto method = H_GET;
    lua_getfield(L, 1, ("Method"));
    if (lua_isstring(L, -1))
    {
        std::string method_str = lua_tostring(L, -1);
        std::transform(method_str.begin(), method_str.end(), method_str.begin(), ::tolower);
        if (!request_method_map.count(method_str))
            luaL_error(L, ("invalid request method: '%s'"), method_str.c_str());

        method = request_method_map[method_str];
    }
    lua_pop(L, 1);

    httplib::Headers headers;
    lua_getfield(L, 1, ("Headers"));
    if (lua_istable(L, -1))
    {
        lua_pushnil(L);
        while (lua_next(L, -2))
        {
            if (!lua_isstring(L, -2) || !lua_isstring(L, -1))
                luaL_error(L, ("'Headers' must have string keys/values"));

            std::string key = lua_tostring(L, -2);
            if (_stricmp(key.c_str(), ("Content-Length")) == 0)
                luaL_error(L, ("'Content-Length' cannot be overwritten"));

            headers.insert({key, lua_tostring(L, -1)});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    std::string cookie_header;
    lua_getfield(L, 1, ("Cookies"));
    if (lua_istable(L, -1))
    {
        lua_pushnil(L);
        while (lua_next(L, -2))
        {
            if (!lua_isstring(L, -2) || !lua_isstring(L, -1))
                luaL_error(L, ("'Cookies' must have string keys/values"));

            if (!cookie_header.empty())
                cookie_header += ("; ");
            cookie_header += lua_tostring(L, -2);
            cookie_header += ("=");
            cookie_header += lua_tostring(L, -1);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    if (!cookie_header.empty())
        headers.insert({("Cookie"), cookie_header});

    std::string body;
    lua_getfield(L, 1, ("Body"));
    if (lua_isstring(L, -1))
    {
        if (method == H_GET || method == H_HEAD)
            luaL_error(L, ("'Body' is not allowed for GET/HEAD requests"));

        size_t body_len = 0;
        const char* body_ptr = lua_tolstring(L, -1, &body_len);
        if (body_ptr)
            body.assign(body_ptr, body_len);
    }
    lua_pop(L, 1);

    std::string game_id;
    std::string place_id;
    read_game_ids(L, game_id, place_id);

    std::string hwid = get_hwid();

    nlohmann::json session_id_json;
    session_id_json[("GameId")] = game_id;
    session_id_json[("PlaceId")] = place_id;

    auto has_header = [&](const std::string& key) -> bool
    {
        for (auto& h : headers)
            if (_stricmp(h.first.c_str(), key.c_str()) == 0)
                return true;
        return false;
    };

    const bool luarmorTarget = IsLuarmorUrl(url);
    if (!has_header(("User-Agent")))
        headers.insert({("User-Agent"), luarmorTarget ? ("Seliware/1.0") : ModuleInfo::ExecutorUserAgent});
    if (!has_header(("Roblox-Session-Id")))
        headers.insert({("Roblox-Session-Id"), session_id_json.dump()});
    if (!has_header(("Roblox-Place-Id")))
        headers.insert({("Roblox-Place-Id"), place_id});
    if (!has_header(("Roblox-Game-Id")))
        headers.insert({("Roblox-Game-Id"), game_id});
    if (!has_header(("Exploit-Identifier")))
        headers.insert({("Exploit-Identifier"), luarmorTarget ? ("Seliware") : ModuleInfo::ExecutorName});
    if (!has_header(("Exploit-Guid")))
        headers.insert({("Exploit-Guid"), hwid});
    if (!has_header(("Fingerprint")))
        headers.insert({("Fingerprint"), hwid});
    if (luarmorTarget)
    {
        if (!has_header(("Seliware-Fingerprint")))
            headers.insert({("Seliware-Fingerprint"), hwid});
        if (!has_header(("Seliware-User-Identifier")))
            headers.insert({("Seliware-User-Identifier"), hwid});
    }
    else
    {
        if (!has_header((ModuleInfo::FingerprintHeader)))
            headers.insert({(ModuleInfo::FingerprintHeader), hwid});
        if (!has_header((ModuleInfo::UserIdentifierHeader)))
            headers.insert({(ModuleInfo::UserIdentifierHeader), hwid});
    }
    if (!has_header(("Accept")))
        headers.insert({("Accept"), ("*/*")});

    std::string content_type;
    for (auto it = headers.begin(); it != headers.end(); ++it)
    {
        if (_stricmp(it->first.c_str(), "Content-Type") == 0)
        {
            content_type = it->second;
            headers.erase(it);
            break;
        }
    }

    return Yielding::YieldExecution(
        L,
        [=]() -> std::function<int(lua_State*)>
        {
            LOG_TRACE("HTTP", "request started: method=%d url=%s", static_cast<int>(method), url.c_str());
            auto response = std::make_shared<http_result_t>(do_request(method, url, headers, body, content_type));
            LOG_TRACE("HTTP", "request finished: url=%s success=%d status=%d bytes=%zu error=%s", url.c_str(),
                      response->success ? 1 : 0, response->status_code, response->body.size(), response->error.c_str());

            return [response](lua_State* L) -> int
            {
                if (!response->success)
                {
                    lua_pushstring(L, (("request failed: ") + response->error).c_str());
                    return 1;
                }

                lua_newtable(L);
                lua_pushboolean(L, response->status_code >= 200 && response->status_code < 300);
                lua_setfield(L, -2, ("Success"));

                lua_pushinteger(L, response->status_code);
                lua_setfield(L, -2, ("StatusCode"));

                std::string phrase = get_status_phrase(response->status_code);
                lua_pushstring(L, phrase.c_str());
                lua_setfield(L, -2, ("StatusMessage"));

                lua_newtable(L);
                for (auto& header : response->headers)
                {
                    lua_pushstring(L, header.first.c_str());
                    lua_pushstring(L, header.second.c_str());
                    lua_settable(L, -3);
                }
                lua_setfield(L, -2, ("Headers"));

                lua_newtable(L);
                auto set_cookie_range = response->headers.equal_range(("Set-Cookie"));
                for (auto it = set_cookie_range.first; it != set_cookie_range.second; ++it)
                {
                    const std::string& cookie = it->second;
                    size_t eq = cookie.find('=');
                    size_t sc = cookie.find(';');
                    if (eq == std::string::npos)
                        continue;
                    std::string key = cookie.substr(0, eq);
                    std::string val = cookie.substr(eq + 1, (sc == std::string::npos ? cookie.size() : sc) - eq - 1);
                    lua_pushstring(L, key.c_str());
                    lua_pushstring(L, val.c_str());
                    lua_settable(L, -3);
                }
                lua_setfield(L, -2, ("Cookies"));

                lua_pushlstring(L, response->body.data(), response->body.size());
                lua_setfield(L, -2, ("Body"));

                return 1;
            };
        });
}

inline int module::core::environment::c_http::http_post(lua_State* L)
{
    std::string url;
    std::string body;
    std::string content_type = ("application/json");

    int arg_offset = 0;
    if (!lua_isstring(L, 1))
    {
        arg_offset = 1;
        luaL_checkstring(L, 2);
    }

    url = lua_tostring(L, 1 + arg_offset);

    if (lua_isstring(L, 2 + arg_offset))
    {
        size_t body_len = 0;
        const char* body_ptr = lua_tolstring(L, 2 + arg_offset, &body_len);
        if (body_ptr)
            body.assign(body_ptr, body_len);
    }

    if (lua_isstring(L, 3 + arg_offset))
        content_type = lua_tostring(L, 3 + arg_offset);
    else if (lua_isnumber(L, 3 + arg_offset))
    {
        int ct = static_cast<int>(lua_tointeger(L, 3 + arg_offset));
        switch (ct)
        {
        case 0:
            content_type = ("application/json");
            break;
        case 1:
            content_type = ("application/xml");
            break;
        case 2:
            content_type = ("application/x-www-form-urlencoded");
            break;
        case 3:
            content_type = ("text/plain");
            break;
        case 4:
            content_type = ("text/xml");
            break;
        default:
            content_type = ("application/json");
            break;
        }
    }

    if (url.find(("http://")) != 0 && url.find(("https://")) != 0)
    {
        luaL_argerror(L, 1 + arg_offset, ("invalid protocol (expected 'http' or 'https')"));
        return 0;
    }

    if (is_url_blocked(url))
    {
        luaL_error(L, ("url is blocked"));
        return 0;
    }

    std::string game_id;
    std::string place_id;
    read_game_ids(L, game_id, place_id);

    std::string hwid = get_hwid();

    using Json = nlohmann::json;
    httplib::Headers headers;
    Json session_id_json;

    session_id_json[("GameId")] = game_id;
    session_id_json[("PlaceId")] = place_id;

    const bool luarmorTarget = IsLuarmorUrl(url);
    headers.insert({("User-Agent"), ("Roblox/WinInet")});
    headers.insert({("Roblox-Session-Id"), session_id_json.dump()});
    headers.insert({("Roblox-Place-Id"), place_id});
    headers.insert({("Roblox-Game-Id"), game_id});
    headers.insert({("Exploit-Identifier"), luarmorTarget ? ("Seliware") : ModuleInfo::ExecutorName});
    headers.insert({("Exploit-Guid"), hwid});
    headers.insert({("Fingerprint"), hwid});
    if (luarmorTarget)
    {
        headers.insert({("Seliware-Fingerprint"), hwid});
        headers.insert({("Seliware-User-Identifier"), hwid});
    }
    else
    {
        headers.insert({ModuleInfo::FingerprintHeader, hwid});
        headers.insert({ModuleInfo::UserIdentifierHeader, hwid});
    }
    headers.insert({("Accept"), ("*/*")});

    return Yielding::YieldExecution(L,
                                    [url, body, headers, content_type]() -> std::function<int(lua_State*)>
                                    {
                                        auto result = std::make_shared<http_result_t>(
                                            do_request(H_POST, url, headers, body, content_type));

                                        return [result](lua_State* L) -> int
                                        {
                                            if (!result->success)
                                            {
                                                lua_pushstring(L, (("http_post failed: ") + result->error).c_str());
                                                return 1;
                                            }

                                            if (result->status_code < 200 || result->status_code >= 300)
                                            {
                                                std::stringstream err;
                                                err << ("http_post returned status: ") << result->status_code;
                                                lua_pushstring(L, err.str().c_str());
                                                return 1;
                                            }

                                            lua_pushlstring(L, result->body.data(), result->body.size());
                                            return 1;
                                        };
                                    });
}

void module::core::environment::c_http::register_lib(lua_State* L)
{
    funcnameinc = 0;

    lua_pushcclosurek(L, c_http::http_get, ("HttpGet"), 0, c_http::http_get_cont);
    Environment->TrackClosure(clvalue(index2addr(L, -1)));
    lua_setglobal(L, ("HttpGet"));
    Environment->make_global(L, ("HttpPost"), c_http::http_post, funcnameinc++);
    Environment->make_global(L, ("request"), c_http::request, funcnameinc++);

    Environment->make_aliases(
        L, c_http::http_get, funcnameinc++,
        {("httpget"), ("HttpGetAsync"), ("httpgetasync"), ("syn_httpget"), ("gethttp"), ("httpGet")});
    Environment->make_aliases(
        L, c_http::http_post, funcnameinc++,
        {("httppost"), ("HttpPostAsync"), ("httppostasync"), ("syn_httppost"), ("posthttp"), ("httpPost")});
    Environment->make_aliases(L, c_http::request, funcnameinc++,
                              {("http_request"), ("httprequest"), ("syn_request"), ("krnl_request"), ("webrequest")});

    lua_newtable(L);
    Environment->make_table_function(L, ("request"), c_http::request, funcnameinc++);
    Environment->make_table_function(L, ("Request"), c_http::request, funcnameinc++);
    Environment->make_table_function(L, ("http_request"), c_http::request, funcnameinc++);
    lua_setglobal(L, ("http"));
}
