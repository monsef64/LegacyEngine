// Display-free manual exercise, no test target or automated runner.
#include "core/ecs.hpp"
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

struct Hot {
    float x = 0, y = 0, z = 0;
};
struct Other {
    int value = 0;
};
struct Missing {
    int value = 0;
};
struct Throwing {
    static int alive;
    static bool fail;
    Throwing() {
        ++alive;
    }
    Throwing(const Throwing&) {
        if (fail) {
            throw std::runtime_error("constructor rejected");
        }
        ++alive;
    }
    Throwing(Throwing&&) {
        if (fail) {
            throw std::runtime_error("constructor rejected");
        }
        ++alive;
    }
    ~Throwing() {
        --alive;
    }
};
int Throwing::alive = 0;
bool Throwing::fail = false;
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto initial = budget.usage(LowMemory::Tag::Entities).current;
    {
        LowMemory::PagedStorage<Hot> pages;
        pages.reserve(64);
        for (unsigned i = 0; i < 64; ++i) {
            pages.push_back(Hot{float(i), 0, 0});
        }
        auto* address = &pages[0];
        pages.reserve(128);
        assert(&pages[0] == address && pages[63].x == 63);
        LowMemory::PagedStorage<Throwing> objects;
        objects.reserve(64);
        Throwing value;
        Throwing::fail = true;
        try {
            objects.push_back(value);
            assert(false);
        } catch (const std::runtime_error&) {
        }
        assert(objects.size() == 0 && Throwing::alive == 1);
        Throwing::fail = false;
        objects.push_back(value);
        objects.pop_back();
        assert(Throwing::alive == 1);
    }
    assert(Throwing::alive == 0);
    {
        World world;
        world.reserveEntities(256);
        world.reserveComponents<Hot>(256, 256);
        world.reserveComponents<Other>(128, 256);
        std::array<Entity, 256> entities;
        for (unsigned i = 0; i < entities.size(); ++i) {
            entities[i] = world.create();
            world.add(entities[i], Hot{float(i), 0, 0});
            if (i < 128) {
                world.add(entities[i], Other{int(i)});
            }
        }
        world.sealStorage(256);
        auto before = allocations.load();
        auto peak = budget.usage(LowMemory::Tag::Entities).peak;
        for (unsigned frame = 0; frame < 1000; ++frame) {
            world.remove<Hot>(entities[200]);
            world.add(entities[200], Hot{});
            world.destroy(entities[255]);
            entities[255] = world.create();
            world.add(entities[255], Hot{});
            world.eachMutable<Hot>([](Entity, Hot& h) { h.y += 1; });
            assert(!world.tryGet<Missing>(entities[0]));
        }
        assert(allocations.load() == before && budget.usage(LowMemory::Tag::Entities).peak == peak);
        const auto fullUsage = budget.usage(LowMemory::Tag::Entities).current;
        try {
            world.create();
            assert(false);
        } catch (const std::runtime_error&) {
        }
        try {
            world.add(entities[200], Other{});
            assert(false);
        } catch (const std::runtime_error&) {
        }
        try {
            world.add(entities[0], Missing{});
            assert(false);
        } catch (const std::runtime_error&) {
        }
        try {
            world.copyEntityFrom(world, entities[0], entities[200]);
            assert(false);
        } catch (const std::runtime_error&) {
        }
        assert(!world.has<Other>(entities[200]) && world.has<Hot>(entities[200]));
        assert(budget.usage(LowMemory::Tag::Entities).current == fullUsage);
        World source;
        auto original = source.create();
        source.add(original, Hot{99, 0, 0});
        auto unrelated = source.create();
        source.add(unrelated, Missing{});
        before = allocations.load();
        world.copyEntityFrom(source, original, entities[200]);
        assert(allocations.load() == before && world.get<Hot>(entities[200]).x == 99);
        auto snapshot = world.snapshot();
        world.destroy(entities[0]);
        world.restore(*snapshot);
        assert(world.alive(entities[0]) && world.entityStorageSealed() &&
               world.componentPoolsSealed());
        before = allocations.load();
        world.destroy(entities[255]);
        auto replacement = world.create();
        world.add(replacement, Hot{});
        assert(allocations.load() == before);
    }
    assert(budget.usage(LowMemory::Tag::Entities).current == initial);
    std::cout
        << "PAGED_ECS_OK page address stability; failed construction/destruction; 1000 sealed remove/add/destroy/create cycles without allocations or peak growth; exhaustion; snapshots; no retained bytes\n";
}
