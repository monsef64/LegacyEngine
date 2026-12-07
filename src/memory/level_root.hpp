#pragma once
#include "memory/arena.hpp"
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>
#include <vector>
namespace LowMemory {
// Segmented linear root: stable component pages; no individual page free.
// Owners run component destructors before releasing their shared root reference.
// Mutations are confined to a World's owning thread (snapshots use fresh roots).
class LevelRoot {
    inline static std::atomic<std::size_t> totalReserved_{0}, peakReserved_{0}, roots_{0};
    std::vector<std::unique_ptr<Arena>> blocks_;
    std::size_t count_ = 0, reserved_ = 0, limit_, steady_ = 0, loadPeak_ = 0;

  public:
    explicit LevelRoot(std::size_t legacyLimit = SIZE_MAX) : limit_(SIZE_MAX) {
        (void)legacyLimit; // retained source compatibility, not a memory ceiling
        ++roots_;
    }
    ~LevelRoot() {
        totalReserved_.fetch_sub(reserved_, std::memory_order_relaxed);
        --roots_;
    }
    LevelRoot(const LevelRoot&) = delete;
    LevelRoot& operator=(const LevelRoot&) = delete;
    struct Totals {
        std::size_t roots, reserved, peakReserved;
    };
    static Totals totals() noexcept {
        return {roots_.load(std::memory_order_relaxed),
                totalReserved_.load(std::memory_order_relaxed),
                peakReserved_.load(std::memory_order_relaxed)};
    }
    void* take(std::size_t bytes, std::size_t alignment) {
        if (!bytes || !alignment || (alignment & (alignment - 1))) {
            throw std::bad_alloc();
        }
        if (count_) {
            if (auto* p = blocks_[count_ - 1]->take(bytes, alignment)) {
                return p;
            }
        }
        if (bytes > SIZE_MAX - alignment) {
            throw std::bad_alloc();
        }
        const auto size = std::max<std::size_t>(256 * 1024, bytes + alignment);
        if (reserved_ > limit_ || size > limit_ - reserved_) {
            throw std::bad_alloc();
        }
        auto block = std::make_unique<Arena>(coreBudget(), Tag::Level, size);
        auto* p = block->take(bytes, alignment);
        if (!p) {
            throw std::bad_alloc();
        }
        blocks_.push_back(std::move(block));
        ++count_;
        reserved_ += size;
        const auto total = totalReserved_.fetch_add(size, std::memory_order_relaxed) + size;
        auto peak = peakReserved_.load(std::memory_order_relaxed);
        while (peak < total &&
               !peakReserved_.compare_exchange_weak(peak, total, std::memory_order_relaxed)) {
        }
        return p;
    }
    std::size_t reserved() const noexcept {
        return reserved_;
    }
    std::size_t used() const noexcept {
        std::size_t bytes = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            bytes += blocks_[i]->used();
        }
        return bytes;
    }
    std::size_t limit() const noexcept {
        return limit_;
    }
    void loaded() noexcept {
        steady_ = used();
        loadPeak_ = reserved_;
    }
    std::size_t steady() const noexcept {
        return steady_;
    }
    std::size_t loadPeak() const noexcept {
        return loadPeak_;
    }
};
inline std::shared_ptr<LevelRoot> makeLevelRoot(std::size_t limit = SIZE_MAX) {
    return std::allocate_shared<LevelRoot>(TrackedAllocator<LevelRoot, Tag::Level>{}, limit);
}
} // namespace LowMemory
