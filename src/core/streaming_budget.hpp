#pragma once
#include "core/resource_deferred.hpp"
#include <chrono>
#include <limits>
#include <new>
#include <utility>

// Owner-thread admission for non-preemptible streaming work. Independent of
// resident memory limits. Worker decode time is not render-thread work time.
namespace Streaming {
using Clock = std::chrono::steady_clock;
struct Limits {
    std::size_t bytes = 8 * 1024 * 1024;
    unsigned operations = 8;
    std::chrono::microseconds time{2000};
};
struct Stats {
    std::size_t bytes = 0, oversizedBytes = 0;
    unsigned operations = 0, deferred = 0;
    Clock::duration elapsed{};
};
class Budget {
    Stats stats_;
    unsigned activeWork_ = 0;
    Clock::time_point started_{};
    using Now = Clock::time_point (*)() noexcept;
    Now now_;
    Clock::duration elapsedNow() const noexcept {
        return stats_.elapsed + (activeWork_ ? now_() - started_ : Clock::duration{});
    }

  public:
    explicit Budget(Now now = &Clock::now) noexcept : now_(now) {}
    Limits limits;
    // Only the application/loading frame resets this; never a renderer/pass/cache.
    void beginFrame() noexcept {
        stats_ = {};
        if (activeWork_) {
            started_ = now_();
        }
    }
    Stats stats() const noexcept {
        auto result = stats_;
        result.elapsed = elapsedNow();
        return result;
    }
    bool available(std::size_t bytes) const noexcept {
        if (!limits.operations || !limits.bytes || limits.time.count() <= 0 ||
            stats_.operations >= limits.operations || elapsedNow() >= limits.time) {
            return false;
        }
        // One atomic oversized operation may run alone, avoiding permanent
        // starvation for valid large assets. Resident limits still apply.
        return !stats_.operations ||
               (stats_.bytes <= limits.bytes && bytes <= limits.bytes - stats_.bytes);
    }
    bool charge(std::size_t bytes) noexcept {
        if (!available(bytes)) {
            ++stats_.deferred;
            return false;
        }
        ++stats_.operations;
        stats_.bytes = bytes > std::numeric_limits<std::size_t>::max() - stats_.bytes
                           ? std::numeric_limits<std::size_t>::max()
                           : stats_.bytes + bytes;
        if (bytes > limits.bytes) {
            stats_.oversizedBytes = bytes - limits.bytes;
        }
        return true;
    }
    void elapsed(Clock::duration duration) noexcept {
        stats_.elapsed += duration;
    }
    // Nested tickets measure the union of synchronous owner-thread time,
    // not the sum of overlapping outer publication/inner reclaim scopes.
    void beginWork() noexcept {
        if (!activeWork_++) {
            started_ = now_();
        }
    }
    void endWork() noexcept {
        if (activeWork_ && !--activeWork_) {
            stats_.elapsed += now_() - started_;
        }
    }
};
inline Budget& shared() {
    static Budget budget;
    return budget;
}
// Charge before expensive work; time is accumulated even on failure. No heap
// allocation on the successful path. Nonthrowing tryCharge supports draw loops.
class Work {
    Budget* budget_;

  public:
    explicit Work(std::size_t bytes, Budget& budget = shared()) : budget_(&budget) {
        if (!budget.charge(bytes)) {
            throw ResourceBudget::Deferred{};
        }
        budget_->beginWork();
    }
    Work(std::size_t bytes, std::nothrow_t) : budget_(&shared()) {
        if (!budget_->charge(bytes)) {
            budget_ = nullptr;
        }
        if (budget_) {
            budget_->beginWork();
        }
    }
    explicit operator bool() const noexcept {
        return budget_ != nullptr;
    }
    ~Work() {
        if (budget_) {
            budget_->endWork();
        }
    }
    Work(const Work&) = delete;
    Work& operator=(const Work&) = delete;
};
} // namespace Streaming
