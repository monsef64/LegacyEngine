// Manual developer walkthrough, no test target.
#include "core/ecs.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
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
struct Hot {
    float x = 0, y = 0, z = 0;
};
struct Missing {
    int value = 0;
};
int main() {
    static_assert(sizeof(Entity) == 4);
    World world;
    auto first = world.create();
    world.add(first, Hot{});
    for (int i = 0; i < 1023; ++i) {
        auto e = world.create();
        world.add(e, Hot{});
    }
    const auto before = allocations.load();
    for (int frame = 0; frame < 100; ++frame) {
        world.eachMutable<Hot>([](Entity, Hot& h) { h.x += 1; });
        world.eachReadOnly<Hot>([](Entity, const Hot& h) { assert(h.x > 0); });
        assert(!world.tryGet<Missing>(first));
        world.remove<Missing>(first);
        world.eachMutable<Hot, Missing>([](Entity, Hot&, Missing&) { assert(false); });
    }
    assert(allocations.load() == before);
    auto snapshot = world.snapshot();
    world.destroy(first);
    assert(!world.alive(first));
    auto reused = world.create();
    assert(reused.index == first.index && reused.generation != first.generation);
    world.restore(*snapshot);
    assert(world.alive(first) && !world.alive(reused));
    World retirement;
    auto old = retirement.create();
    auto h = old;
    for (unsigned g = 0; g < UINT16_MAX; ++g) {
        retirement.destroy(h);
        assert(!retirement.alive(h));
        h = retirement.create();
    }
    assert(h.generation == UINT16_MAX);
    retirement.destroy(h);
    assert(!retirement.alive(h));
    auto next = retirement.create();
    assert(next.index != old.index);
    assert(!retirement.alive(old));
    assert(!world.alive(Entity{70000, 0}));
    assert(!world.alive(Entity{0, 70000}));
    std::cout
        << "COMPACT_ECS_OK Entity=4 bytes; zero allocations in 100 mutable/read-only/missing-component traversals; snapshots; reuse; generation retirement\n";
}
