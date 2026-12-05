// Real Jolt CPU query/event lifecycle, no renderer/context.
// clang-format off
#include <Jolt/Jolt.h>
#include <Jolt/Core/Memory.h>
// clang-format on
#include "core/components.hpp"
#include "memory/budget.hpp"
#include "physics/physics.hpp"
#include <atomic>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
static std::atomic<unsigned> nativeAllocations{0};
static decltype(JPH::Allocate) originalAllocate;
static decltype(JPH::AlignedAllocate) originalAlignedAllocate;
static Entity cube(World& world, Vec3 position, bool trigger = false) {
    auto entity = world.create();
    world.add(entity, Transform{position});
    Collider collider;
    collider.isTrigger = trigger;
    world.add(entity, collider);
    return entity;
}
int main() {
    LowMemory::coreBudget().logger = nullptr;
    Physics physics;
    World world;
    const auto near = cube(world, {0, 0, -2});
    const auto middle = cube(world, {0, 0, -5});
    cube(world, {0, 0, -8});
    physics.update(world, 0);
    const Ray ray{{0, 0, 0}, {0, 0, -1}};
    RayHit closest;
    const auto all = physics.raycastAll(ray, 20);
    assert(all.size() == 3);
    assert(physics.raycast(ray, 20, closest) && closest.entity == near);
    assert(std::abs(closest.distance - all.front().distance) < .0001f);
    std::function<bool(Entity)> filter = [near](Entity entity) { return entity != near; };
    assert(physics.raycast(ray, 20, closest, filter) && closest.entity == middle);
    originalAllocate = JPH::Allocate;
    originalAlignedAllocate = JPH::AlignedAllocate;
    JPH::Allocate = [](std::size_t size) -> void* {
        ++nativeAllocations;
        return originalAllocate(size);
    };
    JPH::AlignedAllocate = [](std::size_t size, std::size_t alignment) -> void* {
        ++nativeAllocations;
        return originalAlignedAllocate(size, alignment);
    };
    for (unsigned i = 0; i < 10000; ++i) {
        assert(physics.raycast(ray, 20, closest) && closest.entity == near);
        assert(physics.raycast(ray, 20, closest, filter) && closest.entity == middle);
    }
    assert(nativeAllocations == 0);
    JPH::Allocate = originalAllocate;
    JPH::AlignedAllocate = originalAlignedAllocate;
    const auto untouched = closest.entity;
    assert(!physics.raycast(ray, -1, closest) && closest.entity == untouched);
    assert(!physics.raycast({{0, 0, 0}, {}}, 20, closest));
    // Static trigger pairs exercise explicit sensor queries and pair-state reuse.
    physics.reset();
    World sensors;
    const auto sensor = cube(sensors, {0, 0, 0}, true);
    const auto target = cube(sensors, {.2f, 0, 0});
    physics.update(sensors, 1.f / 60);
    assert(physics.triggerEvents.size() == 2);
    for (const auto& event : physics.triggerEvents) {
        assert(event.phase == 0);
    }
    for (unsigned i = 0; i < 100; ++i) {
        physics.update(sensors, 1.f / 60);
        assert(physics.triggerEvents.size() == 2);
        for (const auto& event : physics.triggerEvents) {
            assert(event.phase == 1);
        }
    }
    sensors.get<Transform>(target).position = {20, 0, 0};
    physics.update(sensors, 1.f / 60);
    assert(physics.triggerEvents.size() == 2);
    for (const auto& event : physics.triggerEvents) {
        assert(event.phase == 2);
    }
    physics.update(sensors, 1.f / 60);
    assert(physics.triggerEvents.empty());
    sensors.get<Transform>(target).position = {.2f, 0, 0};
    physics.update(sensors, 1.f / 60);
    assert(physics.triggerEvents.size() == 2);
    for (const auto& event : physics.triggerEvents) {
        assert(event.phase == 0);
    }
    sensors.destroy(sensor);
    physics.update(sensors, 1.f / 60);
    for (const auto& event : physics.triggerEvents) {
        assert(event.phase == 2);
    }
    physics.reset();
    assert(physics.triggerEvents.empty() && physics.collisionEvents.empty());
    std::cout
        << "PHYSICS_RUNTIME_OK 20000 closest/filtered ray queries without Jolt allocation; nearest-hit parity; trigger enter/stay/exit/reenter/removal/reset\n";
}
