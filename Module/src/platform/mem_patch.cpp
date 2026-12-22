#include "platform/mem_patch.hpp"

#include <sys/mman.h>
#include <unistd.h>

#include <cstring>

namespace sober::platform
{
namespace
{
size_t page_size()
{
    static const size_t ps = static_cast<size_t>(sysconf(_SC_PAGESIZE));
    return ps;
}
} 

bool patch(void* address, const void* bytes, size_t length)
{
    if (!address || !bytes || length == 0)
        return false;

    const size_t ps = page_size();
    const uintptr_t start = reinterpret_cast<uintptr_t>(address);
    const uintptr_t first_page = start & ~(ps - 1);
    const uintptr_t last_page = (start + length - 1) & ~(ps - 1);
    const size_t span = (last_page - first_page) + ps;
    void* page_addr = reinterpret_cast<void*>(first_page);

    
    
    
    
    if (mprotect(page_addr, span, PROT_READ | PROT_WRITE | PROT_EXEC) != 0)
        return false;

    std::memcpy(address, bytes, length);

    
    
    
    mprotect(page_addr, span, PROT_READ | PROT_EXEC);
    return true;
}
} 
