// Display-free manual exercise; no test target or automatic runner.
#include "memory/budget.hpp"
#include "memory/tracked_allocator.hpp"
#include "particles/particle_update.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#ifdef _WIN32
#include <malloc.h>
#endif
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n) {
    ++allocations;
    if (auto* p = std::malloc(n ? n : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void* operator new(std::size_t n, std::align_val_t value) {
    ++allocations;
    const auto alignment = static_cast<std::size_t>(value);
    if (n > SIZE_MAX - (alignment - 1)) {
        throw std::bad_alloc();
    }
#ifdef _WIN32
    auto* p = _aligned_malloc(n ? n : 1, alignment);
#else
    auto* p = std::aligned_alloc(alignment, ((n ? n : 1) + alignment - 1) & ~(alignment - 1));
#endif
    if (p) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(n, alignment);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    ::operator delete(p, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept {
    ::operator delete(p, a);
}
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto initial = budget.usage(LowMemory::Tag::Particles).current;
    {
        World world;
        auto e = world.create();
        world.add(e, Transform{});
        ParticleSystem settings;
        settings.maxParticles = 64;
        settings.rate = 10000;
        settings.lifetimeMin = settings.lifetimeMax = .2f;
        world.add(e, std::move(settings));
        auto& s = world.get<ParticleSystem>(e);
        assert(s.particles.capacity() == 64);
        const auto bytes = s.particles.storageBytes();
        assert(bytes == 64 * 10 * sizeof(float));
        assert(budget.usage(LowMemory::Tag::Particles).current == initial + bytes);
        std::vector<unsigned, LowMemory::TrackedAllocator<unsigned, LowMemory::Tag::Particles>>
            staging;
        staging.reserve(10000);
        const auto before = allocations.load(), peak = budget.usage(LowMemory::Tag::Particles).peak;
        for (int frame = 0; frame < 1000; ++frame) {
            std::size_t remaining = 50000;
            Particles::step(s, Transform{}, .016f, remaining);
            staging.clear();
            for (unsigned i = 0; i < 10000; ++i) {
                staging.push_back(i);
            }
            assert(s.particles.size() <= 64);
        }
        assert(allocations.load() == before);
        assert(budget.usage(LowMemory::Tag::Particles).peak == peak);
        auto copy = world.snapshot();
        auto count = s.particles.size();
        world.get<ParticleSystem>(e).stop();
        assert(s.particles.empty());
        world.restore(*copy);
        auto& restored = world.get<ParticleSystem>(e);
        assert(restored.particles.size() == count && restored.particles.capacity() == 64);
        restored.stop();
        restored.started = true;
        restored.gravity = {};
        restored.drag = 0;
        Particle shortLife;
        shortLife.lifetime = .01f;
        Particle longLife;
        longLife.position = {5, 0, 0};
        longLife.velocity = {1, 0, 0};
        longLife.lifetime = 1;
        restored.particles.push_back(shortLife);
        restored.particles.push_back(longLife);
        std::size_t room = 50000;
        Particles::step(restored, Transform{}, .05f, room);
        assert(restored.particles.size() == 1);
        assert(std::abs(restored.particles[0].position.x - 5.05f) < .0001f);
        auto smaller = static_cast<ParticleSettings>(restored);
        smaller.maxParticles = 8;
        restored.applySettings(smaller);
        assert(restored.particles.capacity() == 8 && restored.particles.size() == 1);
        // A worker may build/destroy a private level concurrently with the UI.
        std::thread worker([] {
            for (int i = 0; i < 100; ++i) {
                ParticleStorage storage;
                storage.prepare(128);
            }
        });
        for (int i = 0; i < 1000; ++i) {
            (void)budget.usage(LowMemory::Tag::Particles);
        }
        worker.join();
    }
    assert(budget.usage(LowMemory::Tag::Particles).current == initial);
    std::cout
        << "PARTICLE_SOA_OK fixed capacity; zero global-new calls and unchanged tracked peak across 1000 steps; stable compaction; snapshots; resize; worker accounting; no retained bytes\n";
}
