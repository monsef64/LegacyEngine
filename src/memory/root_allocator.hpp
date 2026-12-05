#pragma once
#include "memory/level_root.hpp"
#include <limits>
namespace LowMemory {
// STL metadata adaptor. Vector reallocation abandons the old range until root
// unload; reserve explicitly before gameplay. Copy assignment keeps destination
// ownership, move assignment transfers the source allocation domain.
template <class T> struct RootAllocator {
    using value_type = T;
    using propagate_on_container_move_assignment = std::true_type;
    using is_always_equal = std::false_type;
    std::shared_ptr<LevelRoot> root;
    RootAllocator() = default;
    explicit RootAllocator(std::shared_ptr<LevelRoot> owner) : root(std::move(owner)) {}
    template <class U> RootAllocator(const RootAllocator<U>& other) noexcept : root(other.root) {}
    T* allocate(std::size_t n) {
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        if (!n) {
            return nullptr;
        }
        return static_cast<T*>(root ? root->take(n * sizeof(T), alignof(T))
                                    : trackedAllocate(Tag::Entities, n * sizeof(T), alignof(T)));
    }
    void deallocate(T* p, std::size_t n) noexcept {
        if (!root) {
            trackedFree(Tag::Entities, p, n * sizeof(T), alignof(T));
        }
    }
    template <class U> bool operator==(const RootAllocator<U>& other) const noexcept {
        return root == other.root;
    }
    template <class U> bool operator!=(const RootAllocator<U>& other) const noexcept {
        return !(*this == other);
    }
};
} // namespace LowMemory
