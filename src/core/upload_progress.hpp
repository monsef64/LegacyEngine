#pragma once
#include "core/streaming_budget.hpp"
#include <algorithm>
#include <stdexcept>

// Resumable byte-copy progress. Allocation/publication are separate operations.
// next never uses Streaming's oversized-first-operation escape hatch.
class UploadProgress {
    std::size_t copied_ = 0;

  public:
    std::size_t copied() const noexcept {
        return copied_;
    }
    std::size_t next(std::size_t total,
                     std::size_t boundary,
                     Streaming::Budget& budget = Streaming::shared(),
                     std::size_t quantum = 1024 * 1024) const {
        if (copied_ > total || boundary < copied_ || boundary > total) {
            throw std::logic_error("Invalid upload progress boundary");
        }
        if (copied_ == total) {
            return 0;
        }
        const auto used = budget.stats().bytes;
        if (!budget.available(0) || used >= budget.limits.bytes || !quantum) {
            throw ResourceBudget::Deferred{};
        }
        const auto bytes =
            std::min({total - copied_, boundary - copied_, quantum, budget.limits.bytes - used});
        if (!bytes) {
            throw std::logic_error("Empty upload boundary");
        }
        return bytes;
    }
    void commit(std::size_t bytes) noexcept {
        copied_ += bytes;
    }
};
