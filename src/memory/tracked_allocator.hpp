#pragma once
#include "memory/budget.hpp"
#include <limits>
#include <new>
#include <type_traits>
namespace LowMemory {
// STL adapter for long-lived, explicitly reserved containers. It does not make
// vector growth frame-safe: callers must reserve before steady-state traversal.
// C realloc family only: never pass pointers from aligned trackedAllocate.
// Reserves new size before realloc; counts a conservative old+new resize peak.
// Self-describing aligned heap blocks for third-party callbacks without sizes
// on free. Account allocation header/padding; never mix with other families.
void* ownedAllocate(Tag, std::size_t bytes, std::size_t alignment) noexcept;
void ownedFree(void*) noexcept;
void* ownedReallocate(void*, std::size_t bytes) noexcept;
void* trackedReallocate(Tag, void*, std::size_t oldBytes, std::size_t newBytes) noexcept;
void* trackedAllocate(Tag, std::size_t, std::size_t);
void trackedFree(Tag, void*, std::size_t, std::size_t) noexcept;
template <class T, Tag tag> struct TrackedAllocator {
    using value_type = T;
    using is_always_equal = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    template <class U> struct rebind {
        using other = TrackedAllocator<U, tag>;
    };
    TrackedAllocator() noexcept = default;
    template <class U> TrackedAllocator(const TrackedAllocator<U, tag>&) noexcept {}
    T* allocate(std::size_t n) {
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        if constexpr (tag == Tag::Documents) {
            // JSON frees nodes through newly constructed allocators. Store the
            // effective tag in each block so model-owned DOMs can outlive scope.
            auto* pointer = ownedAllocate(tag, n * sizeof(T), alignment());
            if (!pointer) {
                throw std::bad_alloc();
            }
            return static_cast<T*>(pointer);
        } else {
            return static_cast<T*>(trackedAllocate(tag, n * sizeof(T), alignment()));
        }
    }
    void deallocate(T* p, std::size_t n) noexcept {
        if constexpr (tag == Tag::Documents) {
            ownedFree(p);
        } else {
            trackedFree(tag, p, n * sizeof(T), alignment());
        }
    }
    static constexpr std::size_t alignment() noexcept {
        return alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
    }
};
template <class T, class U, Tag tag>
constexpr bool operator==(TrackedAllocator<T, tag>, TrackedAllocator<U, tag>) noexcept {
    return true;
}
template <class T, class U, Tag tag>
constexpr bool operator!=(TrackedAllocator<T, tag>, TrackedAllocator<U, tag>) noexcept {
    return false;
}
} // namespace LowMemory
