#pragma once
#include "memory/staging_reservation.hpp"
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <limits>
#include <new>
namespace LowMemory {
// Exact backing accounting for temporary containers, unlike logical reservations
// around external decoders. Do not reserve the same bytes with both mechanisms.
template <class T> struct StagingAllocator {
    using value_type = T;
    using is_always_equal = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    template <class U> struct rebind {
        using other = StagingAllocator<U>;
    };
    StagingAllocator() noexcept = default;
    template <class U> StagingAllocator(const StagingAllocator<U>&) noexcept {}
    static constexpr std::size_t alignment = std::max(alignof(T), alignof(std::max_align_t));
    T* allocate(std::size_t n) {
        if (n > std::numeric_limits<std::size_t>::max() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        const auto bytes = n * sizeof(T);
        if (!bytes) {
            return nullptr;
        }
        auto& budget = coreBudget();
        const auto tag = allocationTag(Tag::Staging);
        if (tag != Tag::Meshes && (bytes > budget.usage(tag).limit || bytes > budget.limit())) {
            throw std::length_error("Staging buffer exceeds configured limit");
        }
        if (!budget.fits(tag, bytes)) {
            throw ResourceBudget::Deferred{};
        }
        auto* pointer = ownedAllocate(tag, bytes, alignment);
        if (!pointer) {
            throw std::bad_alloc();
        }
        return static_cast<T*>(pointer);
    }
    void deallocate(T* pointer, std::size_t) noexcept {
        ownedFree(pointer); // actual tag survives scope exit and cross-thread moves
    }
};
template <class T, class U>
constexpr bool operator==(StagingAllocator<T>, StagingAllocator<U>) noexcept {
    return true;
}
template <class T, class U>
constexpr bool operator!=(StagingAllocator<T>, StagingAllocator<U>) noexcept {
    return false;
}
} // namespace LowMemory
