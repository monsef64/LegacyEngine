// Manual-only mutation/nesting exercise with counted global allocations.
#include "core/ecs.hpp"
#include "rendering/mesh.hpp"
#include <array>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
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

struct Value {
    int n = 0;
};
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    {
        World world;
        std::array<Entity, 128> entities;
        for (auto& e : entities) {
            e = world.create();
            world.add(e, Value{});
        }
        world.reserveExistingStorage(128, 128);
        world.sealStorage(256);
        LowMemory::reserveTraversalScratch(256, 2, true);
        const auto before = allocations.load(), peak = budget.peak();
        for (unsigned cycle = 0; cycle < 1000; ++cycle) {
            unsigned count = 0;
            world.each<Value>([&](Entity e, Value&) {
                ++count;
                if (e == entities[0]) {
                    world.destroy(entities[127]);
                    entities[127] = world.create();
                    world.add(entities[127], Value{});
                    unsigned nested = 0;
                    world.each<Value>([&](Entity, Value& v) {
                        ++nested;
                        ++v.n;
                    });
                    assert(nested == 128);
                }
            });
            assert(count == 127); // snapshot must not visit the replacement generation
        }
        assert(allocations.load() == before && budget.peak() == peak);
        bool exhausted = false;
        try {
            LowMemory::TraversalSnapshot outer(1), inner(1), tooDeep(1);
        } catch (const std::length_error&) {
            exhausted = true;
        }
        assert(exhausted);
        unsigned count = 0;
        world.each<Value>([&](Entity, Value&) { ++count; });
        assert(count == 128);
        LowMemory::releaseTraversalScratch();
    }
    assert(budget.current() == baseline);
    MeshSlotIdentity slot;
    auto old = MeshHandle::make(5, 0);
    assert(slot.matches(old, 5) && old.id == 5);
    slot.invalidate();
    assert(!slot.matches(old, 5));
    auto fresh = MeshHandle::make(5, slot.generation);
    assert(slot.matches(fresh, 5));
    for (unsigned i = 1; i < UINT16_MAX; ++i) {
        slot.invalidate();
    }
    assert(slot.generation == UINT16_MAX && !slot.retired);
    slot.invalidate();
    assert(slot.retired);
    assert(!slot.matches(MeshHandle::make(5, UINT16_MAX), 5) && !MeshHandle{});
    std::cout
        << "TRAVERSAL_SCRATCH_OK 1000 nested mutation cycles without global-new or peak growth; generation-safe snapshots; sealed exhaustion/unwind; released tracking; mesh generation retirement (no GPU)\n";
}
