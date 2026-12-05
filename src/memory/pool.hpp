#pragma once
#include "memory/budget.hpp"
#include "memory/handles.hpp"
#include <new>
#include <type_traits>
#include <utility>
namespace LowMemory {
// Raw fixed-stride slots. Metadata and payload owned by pool; get() pointers
// are transient borrows only. No per-object allocation. Single-threaded.
class Pool {
    struct Slot {
        std::uint32_t next;
        std::uint16_t generation;
        bool live;
    };
    Budget& budget_;
    void* data_ = nullptr;
    Slot* slots_ = nullptr;
    std::size_t stride_ = 0, alignment_ = 0, bytes_ = 0, metadata_ = 0;
    std::uint32_t capacity_ = 0, free_ = UINT32_MAX, live_ = 0;
    Tag tag_;

  public:
    Pool(Budget&, Tag, std::uint32_t count, std::size_t size, std::size_t alignment) noexcept;
    ~Pool(); // caller must destroy typed objects before pool destruction
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    Handle acquire() noexcept;
    Handle liveAt(std::uint32_t index) const noexcept;
    bool release(Handle) noexcept;
    void* get(Handle) noexcept;
    std::uint32_t count() const noexcept {
        return live_;
    }
    std::uint32_t capacity() const noexcept {
        return capacity_;
    }
};
// Owns live objects; destructors must not throw. Object constructors must not
// allocate if used in a steady-state frame loop.
template <class T> class ObjectPool {
    Pool pool_;

  public:
    ObjectPool(Budget& b, Tag t, std::uint32_t n) : pool_(b, t, n, sizeof(T), alignof(T)) {}
    ~ObjectPool() {
        for (std::uint32_t i = 0; i < pool_.capacity(); ++i) {
            auto h = pool_.liveAt(i);
            if (h) {
                destroy(h);
            }
        }
    }
    template <class... A> Handle create(A&&... a) {
        auto h = pool_.acquire();
        if (!h) {
            return {};
        }
        try {
            new (pool_.get(h)) T(std::forward<A>(a)...);
        } catch (...) {
            pool_.release(h);
            throw;
        }
        return h;
    }
    T* get(Handle h) noexcept {
        return static_cast<T*>(pool_.get(h));
    }
    bool destroy(Handle h) noexcept {
        auto* p = get(h);
        if (!p) {
            return false;
        }
        p->~T();
        return pool_.release(h);
    }
};
} // namespace LowMemory
