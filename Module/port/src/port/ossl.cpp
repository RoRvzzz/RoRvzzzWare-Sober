#include "port/ossl.hpp"

#include <dlfcn.h>
#include <sys/random.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <vector>

namespace sober::port::ossl
{
namespace
{
using EVP_MD = void;
using EVP_CIPHER = void;
using EVP_CIPHER_CTX = void;
using ENGINE = void;

constexpr int kCtrlGcmSetIvLen = 0x9; 
constexpr int kCtrlGcmGetTag = 0x10;  
constexpr int kCtrlGcmSetTag = 0x11;  

struct Api
{
    void* lib = nullptr;
    const char* soname = nullptr;
    const EVP_MD* (*get_digestbyname)(const char*) = nullptr;
    int (*Digest)(const void*, size_t, unsigned char*, unsigned int*, const EVP_MD*, ENGINE*) = nullptr;
    const EVP_CIPHER* (*get_cipherbyname)(const char*) = nullptr;
    EVP_CIPHER_CTX* (*ctx_new)() = nullptr;
    void (*ctx_free)(EVP_CIPHER_CTX*) = nullptr;
    int (*CipherInit_ex)(EVP_CIPHER_CTX*, const EVP_CIPHER*, ENGINE*, const unsigned char*, const unsigned char*,
                         int) = nullptr;
    int (*CipherUpdate)(EVP_CIPHER_CTX*, unsigned char*, int*, const unsigned char*, int) = nullptr;
    int (*CipherFinal_ex)(EVP_CIPHER_CTX*, unsigned char*, int*) = nullptr;
    int (*set_padding)(EVP_CIPHER_CTX*, int) = nullptr;
    int (*ctx_ctrl)(EVP_CIPHER_CTX*, int, int, void*) = nullptr;
    bool ok = false;
};

template <typename F> bool Bind(void* lib, F& fn, const char* name)
{
    fn = reinterpret_cast<F>(::dlsym(lib, name));
    return fn != nullptr;
}

const Api& GetApi()
{
    static Api api;
    static std::once_flag once;
    std::call_once(once, [] {
        static const char* const names[] = {"libcrypto.so.3", "libcrypto.so.4", "libcrypto.so"};
        for (const char* n : names)
        {
            api.lib = ::dlopen(n, RTLD_NOW | RTLD_LOCAL);
            if (api.lib)
            {
                api.soname = n;
                break;
            }
        }
        if (!api.lib)
            return;
        api.ok = Bind(api.lib, api.get_digestbyname, "EVP_get_digestbyname") &&
                 Bind(api.lib, api.Digest, "EVP_Digest") &&
                 Bind(api.lib, api.get_cipherbyname, "EVP_get_cipherbyname") &&
                 Bind(api.lib, api.ctx_new, "EVP_CIPHER_CTX_new") && Bind(api.lib, api.ctx_free, "EVP_CIPHER_CTX_free") &&
                 Bind(api.lib, api.CipherInit_ex, "EVP_CipherInit_ex") &&
                 Bind(api.lib, api.CipherUpdate, "EVP_CipherUpdate") &&
                 Bind(api.lib, api.CipherFinal_ex, "EVP_CipherFinal_ex") &&
                 Bind(api.lib, api.set_padding, "EVP_CIPHER_CTX_set_padding") &&
                 Bind(api.lib, api.ctx_ctrl, "EVP_CIPHER_CTX_ctrl");
    });
    return api;
}

size_t BlockSize(const char* name)
{
    return (strcasecmp(name, "sha384") == 0 || strcasecmp(name, "sha512") == 0) ? 128 : 64;
}

const char* CipherName(AesMode mode, size_t keyLen)
{
    const int bits = keyLen == 16 ? 128 : keyLen == 24 ? 192 : keyLen == 32 ? 256 : 0;
    if (!bits)
        return nullptr;
    static const char* const table[6][3] = {
        {"aes-128-ecb", "aes-192-ecb", "aes-256-ecb"}, {"aes-128-cbc", "aes-192-cbc", "aes-256-cbc"},
        {"aes-128-ctr", "aes-192-ctr", "aes-256-ctr"}, {"aes-128-cfb", "aes-192-cfb", "aes-256-cfb"},
        {"aes-128-ofb", "aes-192-ofb", "aes-256-ofb"}, {"aes-128-gcm", "aes-192-gcm", "aes-256-gcm"}};
    return table[static_cast<int>(mode)][bits == 128 ? 0 : bits == 192 ? 1 : 2];
}

struct CtxGuard
{
    const Api& api;
    EVP_CIPHER_CTX* ctx;
    ~CtxGuard()
    {
        if (ctx)
            api.ctx_free(ctx);
    }
};
} 

bool available()
{
    return GetApi().ok;
}

const char* which()
{
    return GetApi().soname ? GetApi().soname : "(none)";
}

bool random(void* out, size_t size)
{
    auto* p = static_cast<unsigned char*>(out);
    while (size > 0)
    {
        const ssize_t r = ::getrandom(p, size, 0);
        if (r < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        p += r;
        size -= static_cast<size_t>(r);
    }
    return true;
}

bool digest(const char* name, const void* data, size_t size, std::string& out)
{
    const Api& api = GetApi();
    if (!api.ok || !name)
        return false;
    const EVP_MD* md = api.get_digestbyname(name);
    if (!md)
        return false;
    unsigned char buf[64];
    unsigned int len = 0;
    if (api.Digest(data, size, buf, &len, md, nullptr) != 1 || len > sizeof(buf))
        return false;
    out.assign(reinterpret_cast<const char*>(buf), len);
    return true;
}

bool hmac(const char* name, const void* key, size_t keyLen, const void* data, size_t size, std::string& out)
{
    if (!name)
        return false;
    const size_t block = BlockSize(name);
    std::string k(static_cast<const char*>(key), keyLen);
    if (k.size() > block && !digest(name, k.data(), k.size(), k))
        return false;
    k.resize(block, '\0');

    std::string inner(block, '\0'), outer(block, '\0');
    for (size_t i = 0; i < block; ++i)
    {
        inner[i] = static_cast<char>(k[i] ^ 0x36);
        outer[i] = static_cast<char>(k[i] ^ 0x5c);
    }
    inner.append(static_cast<const char*>(data), size);
    std::string innerHash;
    if (!digest(name, inner.data(), inner.size(), innerHash))
        return false;
    outer += innerHash;
    return digest(name, outer.data(), outer.size(), out);
}

bool aes(AesMode mode, bool encrypt, const std::string& key, const std::string& iv, std::string& data)
{
    const Api& api = GetApi();
    if (!api.ok)
        return false;
    const char* cname = CipherName(mode, key.size());
    if (!cname)
        return false;
    const EVP_CIPHER* cipher = api.get_cipherbyname(cname);
    if (!cipher)
        return false;
    if (data.size() > static_cast<size_t>(INT32_MAX) - 32)
        return false;

    const bool gcm = mode == AesMode::GCM;
    constexpr size_t kTag = 16;
    std::string input = data;
    std::string tag;
    if (gcm)
    {
        if (iv.size() < 12)
            return false;
        if (!encrypt)
        {
            if (input.size() < kTag)
                return false;
            tag = input.substr(input.size() - kTag);
            input.resize(input.size() - kTag);
        }
    }
    else if (mode != AesMode::ECB && iv.size() < 16)
    {
        return false;
    }

    CtxGuard g{api, api.ctx_new()};
    if (!g.ctx)
        return false;
    const int enc = encrypt ? 1 : 0;
    if (api.CipherInit_ex(g.ctx, cipher, nullptr, nullptr, nullptr, enc) != 1)
        return false;
    if (gcm && api.ctx_ctrl(g.ctx, kCtrlGcmSetIvLen, 12, nullptr) != 1)
        return false;
    const auto* keyp = reinterpret_cast<const unsigned char*>(key.data());
    const auto* ivp = mode == AesMode::ECB ? nullptr : reinterpret_cast<const unsigned char*>(iv.data());
    if (api.CipherInit_ex(g.ctx, nullptr, nullptr, keyp, ivp, enc) != 1)
        return false;
    if (mode == AesMode::ECB || mode == AesMode::CBC)
        api.set_padding(g.ctx, 1);
    if (gcm && !encrypt && api.ctx_ctrl(g.ctx, kCtrlGcmSetTag, static_cast<int>(kTag), tag.data()) != 1)
        return false;

    std::vector<unsigned char> out(input.size() + 32);
    int n1 = 0, n2 = 0;
    if (!input.empty() && api.CipherUpdate(g.ctx, out.data(), &n1, reinterpret_cast<const unsigned char*>(input.data()),
                                           static_cast<int>(input.size())) != 1)
        return false;
    if (api.CipherFinal_ex(g.ctx, out.data() + n1, &n2) != 1)
        return false; 
    std::string result(reinterpret_cast<const char*>(out.data()), static_cast<size_t>(n1 + n2));
    if (gcm && encrypt)
    {
        unsigned char t[kTag];
        if (api.ctx_ctrl(g.ctx, kCtrlGcmGetTag, static_cast<int>(kTag), t) != 1)
            return false;
        result.append(reinterpret_cast<const char*>(t), kTag);
    }
    data = std::move(result);
    return true;
}
} 
