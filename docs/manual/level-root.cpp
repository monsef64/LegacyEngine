// Manually invoked lifetime/rollback exercise; no automated target.
#include "core/ecs.hpp"
#include "editor/play_mode.hpp"
#include "memory/tracked_allocator.hpp"
#include "terrain/terrain.hpp"
#include <cassert>
#include <iostream>
struct Value {
    static int live;
    int value = 0;
    explicit Value(int v = 0) : value(v) {
        ++live;
    }
    Value(const Value& v) : value(v.value) {
        ++live;
    }
    Value(Value&& v) noexcept : value(v.value) {
        ++live;
    }
    Value& operator=(Value&&) = default;
    Value& operator=(const Value&) = default;
    ~Value() {
        --live;
    }
};
int Value::live = 0;
struct ThrowCopy {
    static bool fail;
    ThrowCopy() = default;
    ThrowCopy(const ThrowCopy&) {
        if (fail) {
            throw 42;
        }
    }
    ThrowCopy(ThrowCopy&&) = default;
    ThrowCopy& operator=(ThrowCopy&&) = default;
};
bool ThrowCopy::fail = false;
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto rootBaseline = LowMemory::LevelRoot::totals();
    {
        World world;
        const auto e = world.create();
        world.add(e, Value{17});
        world.add(e, ThrowCopy{});
        world.reserveExistingStorage();
        world.levelLoaded();
        assert(world.levelMemory().reserved() && world.levelMemory().steady());
        auto snapshot = world.snapshot();
        assert(&snapshot->levelMemory() != &world.levelMemory());
        assert(&snapshot->get<Value>(e) != &world.get<Value>(e));
        world.get<Value>(e).value = 99;
        ThrowCopy::fail = true;
        try {
            world.restore(*snapshot);
            assert(false);
        } catch (int) {
        }
        ThrowCopy::fail = false;
        assert(world.alive(e) && world.get<Value>(e).value == 99);
        world.restore(*snapshot);
        assert(world.get<Value>(e).value == 17);
        snapshot.reset();
        const auto beforePlay = budget.current();
        for (unsigned i = 0; i < 100; ++i) {
            PlayMode play;
            assert(play.play(world));
            world.get<Value>(e).value = 23;
            auto extra = world.create();
            world.add(extra, Value{5});
            assert(play.stop(world));
            assert(world.get<Value>(e).value == 17 && !world.alive(extra));
            assert(budget.current() == beforePlay);
        }
        World loaded;
        auto next = loaded.create();
        loaded.add(next, Value{31});
        const auto* root = &loaded.levelMemory();
        world.adopt(std::move(loaded));
        assert(&world.levelMemory() == root && world.get<Value>(next).value == 31);
        world.unload();
        assert(world.levelMemory().reserved() == 0 && Value::live == 0);
    }
    assert(Value::live == 0 && budget.current() == baseline);
    {
        LowMemory::LevelRoot root(256 * 1024);
        assert(root.take(64, 64));
        bool exhausted = false;
        try {
            root.take(256 * 1024, 64);
        } catch (const std::bad_alloc&) {
            exhausted = true;
        }
        assert(exhausted && root.reserved() == 256 * 1024);
    }
    assert(budget.current() == baseline);
    {
        const auto terrainBaseline = budget.current();
        std::shared_ptr<Terrains::Data> retained;
        {
            World level;
            auto entity = level.create();
            auto& terrain = level.add(entity, Terrain{});
            terrain.data->grass.resize(1000);
            assert(budget.current() >
                   terrainBaseline + terrain.data->heights.capacity() * sizeof(float));
            auto checkpoint = level.snapshot();
            retained = checkpoint->get<Terrain>(entity).data;
            assert(retained == terrain.data);
            level.unload();
            assert(retained->heights.size() == 129 * 129);
        }
        assert(budget.current() > terrainBaseline);
        auto copied = Terrains::makeData(*retained);
        copied->heights[0] = 45;
        assert(retained->heights[0] == 0);
        copied.reset();
        retained.reset();
        assert(budget.current() == terrainBaseline);
    }
    {
        const auto scripts = budget.usage(LowMemory::Tag::Scripts);
        auto* block = static_cast<unsigned char*>(
            LowMemory::trackedReallocate(LowMemory::Tag::Scripts, nullptr, 0, 128));
        assert(block);
        block[0] = 42;
        block = static_cast<unsigned char*>(
            LowMemory::trackedReallocate(LowMemory::Tag::Scripts, block, 128, 256));
        assert(block && block[0] == 42);
        auto* rejected =
            LowMemory::trackedReallocate(LowMemory::Tag::Scripts, block, 256, SIZE_MAX);
        assert(!rejected && block[0] == 42);
        assert(budget.usage(LowMemory::Tag::Scripts).current == scripts.current + 256);
        LowMemory::trackedReallocate(LowMemory::Tag::Scripts, block, 256, 0);
        assert(budget.usage(LowMemory::Tag::Scripts).current == scripts.current);
        assert(budget.usage(LowMemory::Tag::Scripts).blocks == scripts.blocks);
    }
    assert(budget.current() == baseline);
    const auto rootEnd = LowMemory::LevelRoot::totals();
    assert(rootEnd.roots == rootBaseline.roots && rootEnd.reserved == rootBaseline.reserved);
    assert(rootEnd.peakReserved >= 2 * 256 * 1024);
    std::cout
        << "LEVEL_ROOT_OK component pages; independent snapshots; failed restore atomic; 100 Play rollbacks; root transfer; exhaustion; tracked terrain survives shared snapshot/unload; COW release; script realloc rejection preserves old block; destructors and tracking clean\n";
}
