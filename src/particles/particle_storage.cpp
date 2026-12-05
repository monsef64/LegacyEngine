#include "particles/particle_storage.hpp"
#include "memory/budget.hpp"
#include <algorithm>
#include <cassert>
#include <new>
#include <stdexcept>
#include <utility>
ParticleStorage::~ParticleStorage() {
    release();
}
void ParticleStorage::release() noexcept {
    LowMemory::deallocate(
        LowMemory::coreBudget(), LowMemory::Tag::Particles, data_, storageBytes(), 64);
    data_ = nullptr;
    count_ = capacity_ = 0;
}
void ParticleStorage::swap(ParticleStorage& other) noexcept {
    std::swap(data_, other.data_);
    std::swap(count_, other.count_);
    std::swap(capacity_, other.capacity_);
}
ParticleStorage::ParticleStorage(const ParticleStorage& other) {
    prepare(other.capacity_);
    for (std::size_t i = 0; i < other.count_; ++i) {
        push_back(other[i]);
    }
}
ParticleStorage& ParticleStorage::operator=(const ParticleStorage& other) {
    if (this != &other) {
        ParticleStorage copy(other);
        swap(copy);
    }
    return *this;
}
ParticleStorage::ParticleStorage(ParticleStorage&& other) noexcept {
    swap(other);
}
ParticleStorage& ParticleStorage::operator=(ParticleStorage&& other) noexcept {
    if (this != &other) {
        release();
        swap(other);
    }
    return *this;
}
void ParticleStorage::prepare(std::size_t capacity) {
    if (capacity > 10000) {
        throw std::runtime_error("Particle capacity exceeds 10000 per emitter");
    }
    if (capacity == capacity_) {
        return;
    }
    ParticleStorage next;
    if (capacity) {
        next.data_ = static_cast<float*>(LowMemory::allocate(
            LowMemory::coreBudget(), LowMemory::Tag::Particles, capacity * 10 * sizeof(float), 64));
        if (!next.data_) {
            throw std::runtime_error("Particle storage budget exhausted");
        }
        next.capacity_ = static_cast<std::uint16_t>(capacity);
        for (std::size_t i = 0; i < capacity * 10; ++i) {
            new (next.data_ + i) float;
        }
        for (std::size_t i = 0; i < std::min<std::size_t>(count_, capacity); ++i) {
            next.push_back((*this)[i]);
        }
    }
    swap(next);
}
Particle ParticleStorage::operator[](std::size_t i) const noexcept {
    assert(i < count_);
    return {{field(0, i), field(1, i), field(2, i)},
            {field(3, i), field(4, i), field(5, i)},
            field(6, i),
            field(7, i),
            field(8, i),
            field(9, i)};
}
void ParticleStorage::set(std::size_t i, const Particle& p) noexcept {
    assert(i < count_);
    field(0, i) = p.position.x;
    field(1, i) = p.position.y;
    field(2, i) = p.position.z;
    field(3, i) = p.velocity.x;
    field(4, i) = p.velocity.y;
    field(5, i) = p.velocity.z;
    field(6, i) = p.age;
    field(7, i) = p.lifetime;
    field(8, i) = p.size;
    field(9, i) = p.rotation;
}
bool ParticleStorage::push_back(const Particle& p) noexcept {
    if (count_ == capacity_) {
        return false;
    }
    auto i = count_++;
    set(i, p);
    return true;
}
void ParticleStorage::resize(std::size_t size) noexcept {
    if (size < count_) {
        count_ = static_cast<std::uint16_t>(size);
    }
}
