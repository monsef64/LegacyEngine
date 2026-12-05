#pragma once
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

// Append during collection, seal once, then query. Unlike unordered_set::clear,
// clearing a frame does not free/reallocate one node per visible entity.
class FrameIdSet {
    std::vector<std::uint64_t, LowMemory::TrackedAllocator<std::uint64_t, LowMemory::Tag::Frame>>
        ids_;

  public:
    void clear() noexcept {
        ids_.clear();
    }
    void insert(std::uint64_t id) {
        ids_.push_back(id);
    }
    void seal() {
        std::sort(ids_.begin(), ids_.end());
        ids_.erase(std::unique(ids_.begin(), ids_.end()), ids_.end());
    }
    std::size_t count(std::uint64_t id) const noexcept {
        return std::binary_search(ids_.begin(), ids_.end(), id) ? 1 : 0;
    }
};
