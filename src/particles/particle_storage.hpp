#pragma once
#include "core/math.hpp"
#include <cstddef>
#include <cstdint>

struct Particle {
    Vec3 position, velocity;
    float age = 0, lifetime = 1, size = 1, rotation = 0;
};
// Fixed-capacity SoA, one tracked backing allocation. Component owns storage;
// renderer reads value snapshots, never retains pointers. Dense indices are not
// external handles. prepare() is an explicit load/configuration operation, never
// called by step(). Copy preserves capacity and values for Undo/Play rollback.
class ParticleStorage {
    float* data_ = nullptr;
    std::uint16_t count_ = 0, capacity_ = 0;
    float& field(unsigned column, std::size_t i) noexcept {
        return data_[column * std::size_t(capacity_) + i];
    }
    const float& field(unsigned column, std::size_t i) const noexcept {
        return data_[column * std::size_t(capacity_) + i];
    }
    void swap(ParticleStorage&) noexcept;

  public:
    ParticleStorage() = default;
    ~ParticleStorage();
    ParticleStorage(const ParticleStorage&);
    ParticleStorage& operator=(const ParticleStorage&);
    ParticleStorage(ParticleStorage&&) noexcept;
    ParticleStorage& operator=(ParticleStorage&&) noexcept;
    void prepare(std::size_t capacity); // throws on budget/heap failure; preserves old storage
    void release() noexcept;
    void clear() noexcept {
        count_ = 0;
    }
    void resize(std::size_t size) noexcept;   // truncate only; never grow/allocate
    bool push_back(const Particle&) noexcept; // false when full
    Particle operator[](std::size_t) const noexcept;
    void set(std::size_t, const Particle&) noexcept;
    std::size_t size() const noexcept {
        return count_;
    }
    std::size_t capacity() const noexcept {
        return capacity_;
    }
    std::size_t storageBytes() const noexcept {
        return std::size_t(capacity_) * 10 * sizeof(float);
    }
    bool empty() const noexcept {
        return count_ == 0;
    }
};
