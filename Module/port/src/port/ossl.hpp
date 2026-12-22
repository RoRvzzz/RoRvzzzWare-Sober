#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sober::port::ossl
{

bool available();
const char* which();

bool random(void* out, size_t size);

bool digest(const char* name, const void* data, size_t size, std::string& out);

bool hmac(const char* name, const void* key, size_t keyLen, const void* data, size_t size, std::string& out);

enum class AesMode
{
    ECB,
    CBC,
    CTR,
    CFB, 
    OFB,
    GCM
};

bool aes(AesMode mode, bool encrypt, const std::string& key, const std::string& iv, std::string& data);
} 
