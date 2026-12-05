#pragma once
#include "memory/staging_reservation.hpp"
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
        if (bytes > budget.usage(Tag::Staging).limit || bytes > budget.limit()) {
            throw std::length_error("Staging buffer exceeds configured limit");
        }
        if (!budget.acquire(Tag::Staging, bytes)) {
            throw ResourceBudget::Deferred{};
        }
        auto* pointer = ::operator new(bytes, std::align_val_t(alignment), std::nothrow);
        if (!pointer) {
            budget.release(Tag::Staging, bytes);
            throw std::bad_alloc();
        }
        return static_cast<T*>(pointer);
    }
    void deallocate(T* pointer, std::size_t n) noexcept {
        LowMemory::deallocate(coreBudget(), Tag::Staging, pointer, n * sizeof(T), alignment);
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
