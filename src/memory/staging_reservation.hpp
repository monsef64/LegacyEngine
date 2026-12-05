#pragma once
#include "core/resource_deferred.hpp"
#include "memory/budget.hpp"
#include <stdexcept>
#include <utility>
namespace LowMemory {
// Logical reservation for decoder buffers whose allocator is external. Reserve
// before allocating; declare before the payload so it is destroyed after it.
// Reservations may conservatively cover simultaneous decode/filter copies.
class StagingReservation {
    std::size_t bytes_ = 0;

  public:
    StagingReservation() = default;
    ~StagingReservation() {
        reset();
    }
    StagingReservation(const StagingReservation&) = delete;
    StagingReservation& operator=(const StagingReservation&) = delete;
    StagingReservation(StagingReservation&& other) noexcept : bytes_(other.bytes_) {
        other.bytes_ = 0;
    }
    StagingReservation& operator=(StagingReservation&& other) noexcept {
        if (this != &other) {
            reset();
            bytes_ = other.bytes_;
            other.bytes_ = 0;
        }
        return *this;
    }
    void reserve(std::size_t bytes, std::size_t sameJobHeld = 0) {
        if (bytes_) {
            throw std::logic_error("Staging reservation already active");
        }
        if (!bytes) {
            return;
        }
        auto& budget = coreBudget();
        const auto limit = budget.usage(Tag::Staging).limit;
        if (sameJobHeld > limit || bytes > limit - sameJobHeld || sameJobHeld > budget.limit() ||
            bytes > budget.limit() - sameJobHeld) {
            throw std::length_error("Decoded staging request exceeds configured limit");
        }
        if (!budget.acquire(Tag::Staging, bytes)) {
            throw ResourceBudget::Deferred{};
        }
        bytes_ = bytes;
    }
    void reset() noexcept {
        if (bytes_) {
            coreBudget().release(Tag::Staging, std::exchange(bytes_, 0));
        }
    }
    std::size_t bytes() const noexcept {
        return bytes_;
    }
};
} // namespace LowMemory
