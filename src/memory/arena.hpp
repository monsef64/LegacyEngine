#pragma once
#include "memory/budget.hpp"
namespace LowMemory {
// Owns one fixed backing block. Returned pointers are borrowed until reset or
// destruction; arena does NOT run object destructors. Use POD/explicit cleanup.
class Arena {
    Budget& budget_;
    void* data_ = nullptr;
    std::size_t capacity_ = 0, used_ = 0, peak_ = 0;
    Tag tag_;

  public:
    Arena(Budget&, Tag, std::size_t capacity) noexcept;
    ~Arena();
    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;
    void* take(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t)) noexcept;
    void release() noexcept; // return entire backing block; invalidates all borrows
    void reset() noexcept;   // constant-time normally; linear poisoning in debug
    std::size_t used() const noexcept {
        return used_;
    }
    std::size_t peak() const noexcept {
        return peak_;
    }
    std::size_t capacity() const noexcept {
        return capacity_;
    }
};
} // namespace LowMemory
