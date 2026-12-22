#pragma once

#include <cstdint>
#include <stdexcept>
#include <utility>

namespace sober::port
{

struct UnboundGameFunction : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

[[noreturn]] void throw_unbound(const std::uintptr_t* slot);

template <typename FnPtr> struct LazyFn
{
    const std::uintptr_t* slot;

    FnPtr get() const
    {
        return reinterpret_cast<FnPtr>(*slot);
    }
    std::uintptr_t addr() const
    {
        return *slot;
    }
    void* ptr() const
    {
        return reinterpret_cast<void*>(*slot);
    }
    operator FnPtr() const
    {
        return get();
    }
    explicit operator bool() const
    {
        return *slot != 0;
    }
    template <typename... A> decltype(auto) operator()(A&&... args) const
    {
        if (*slot == 0)
            throw_unbound(slot);
        return get()(std::forward<A>(args)...);
    }
};

template <typename T> struct LazyPtr
{
    const std::uintptr_t* slot;

    T* get() const
    {
        return reinterpret_cast<T*>(*slot);
    }
    operator T*() const
    {
        return get();
    }
    T& operator[](std::size_t i) const
    {
        return get()[i];
    }
    explicit operator bool() const
    {
        return *slot != 0;
    }
};
} 
