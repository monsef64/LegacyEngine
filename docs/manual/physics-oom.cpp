// Real Jolt callback OOM containment and reset fault injection, no GPU/context.
// clang-format off
#include <Jolt/Jolt.h>
#include <Jolt/Core/Memory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
// clang-format on
#include "core/components.hpp"
#include "memory/budget.hpp"
#include "physics/physics.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <atomic>
#include <cassert>
#include <iostream>
#ifndef LEGACY_PHYSICS_FAULT_INJECTION
#error This manual requires LEGACY_PHYSICS_FAULT_INJECTION on both translation units
#endif
static Entity actor(World& world, Vec3 position, bool dynamic) {
    const auto entity = world.create();
    world.add(entity, Transform{position});
    world.add(entity, Collider{});
    if (dynamic) {
        RigidBody rigid;
        rigid.useGravity = false;
        world.add(entity, rigid);
    }
    return entity;
}
static void checkStopped(Physics& physics, World& world, Physics::Fault fault) {
    assert(physics.fault() == fault);
    assert(*physics.faultMessage());
    assert(physics.triggerEvents.empty() && physics.collisionEvents.empty());
    unsigned callbacks = 0;
    physics.update(world, 1, [&](float) { ++callbacks; });
    assert(callbacks == 0 && physics.fault() == fault);
    RayHit hit;
    assert(!physics.raycast({{0, 0, 10}, {0, 0, -1}}, 20, hit));
    assert(physics.raycastAll({{0, 0, 10}, {0, 0, -1}}, 20).empty());
    assert(physics.overlapSphere({}, 10).empty());
    assert(physics.checkBox({}, {1, 1, 1}));
    assert(!physics.sphereCast({{0, 0, 10}, {0, 0, -1}}, 20, 1, hit));
}
namespace {
std::atomic<unsigned> nativeCalls{0};
unsigned rejectCall = 0;
decltype(JPH::Allocate) forwardAllocate;
decltype(JPH::AlignedAllocate) forwardAlignedAllocate;
decltype(JPH::Reallocate) forwardReallocate;
void checkpoint() {
    const auto call = ++nativeCalls;
    if (rejectCall && call == rejectCall) {
        throw std::bad_alloc();
    }
}
struct NativeFailureScope {
    explicit NativeFailureScope(unsigned reject) {
        nativeCalls = 0;
        rejectCall = reject;
        forwardAllocate = JPH::Allocate;
        forwardAlignedAllocate = JPH::AlignedAllocate;
        forwardReallocate = JPH::Reallocate;
        JPH::Allocate = [](std::size_t n) -> void* {
            checkpoint();
            return forwardAllocate(n);
        };
        JPH::AlignedAllocate = [](std::size_t n, std::size_t a) -> void* {
            checkpoint();
            return forwardAlignedAllocate(n, a);
        };
        JPH::Reallocate = [](void* p, std::size_t old, std::size_t n) -> void* {
            checkpoint();
            return forwardReallocate(p, old, n);
        };
    }
    ~NativeFailureScope() {
        JPH::Allocate = forwardAllocate;
        JPH::AlignedAllocate = forwardAlignedAllocate;
        JPH::Reallocate = forwardReallocate;
    }
};
void nativeSyncSweep() {
    unsigned calls = 0;
    {
        Physics physics;
        World world;
        actor(world, {}, true);
        NativeFailureScope scope(0);
        physics.update(world, 0);
        calls = nativeCalls;
        assert(physics.fault() == Physics::Fault::None);
    }
    const auto baseline = LowMemory::coreBudget().usage(LowMemory::Tag::Physics);
    for (unsigned rejected = 1; rejected <= calls; ++rejected) {
        {
            Physics physics;
            World world;
            actor(world, {}, true);
            {
                NativeFailureScope scope(rejected);
                physics.update(world, 0);
            }
            checkStopped(physics, world, Physics::Fault::NativeAdmission);
            physics.reset();
            physics.update(world, 1.f / 60);
            assert(physics.fault() == Physics::Fault::None);
        }
        const auto usage = LowMemory::coreBudget().usage(LowMemory::Tag::Physics);
        assert(usage.current == baseline.current && usage.blocks == baseline.blocks);
    }
    std::cout << "PHYSICS_NATIVE_SYNC_OK rejected_each=" << calls << " reset_retry_no_leak=1\n";
}
void nativeCollectorFailure() {
    struct Layers : JPH::BroadPhaseLayerInterface {
        JPH::uint GetNumBroadPhaseLayers() const override {
            return 2;
        }
        JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
            return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
        }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer) const override {
            return "test";
        }
#endif
    } layers;
    struct ObjectFilter : JPH::ObjectVsBroadPhaseLayerFilter {
        bool ShouldCollide(JPH::ObjectLayer, JPH::BroadPhaseLayer) const override {
            return true;
        }
    } objectFilter;
    struct PairFilter : JPH::ObjectLayerPairFilter {
        bool ShouldCollide(JPH::ObjectLayer, JPH::ObjectLayer) const override {
            return true;
        }
    } pairFilter;
    JPH::JobSystemThreadPool jobs(2048, 8, 2);
    jobs.LegacyReserveJobs();
    JPH::PhysicsSystem system;
    system.Init(256, 0, 1024, 256, layers, objectFilter, pairFilter);
    for (bool reduction : {false, true}) {
        auto& api = system.GetBodyInterface();
        JPH::RefConst<JPH::Shape> shape = new JPH::BoxShape({1, 1, 1});
        JPH::BodyCreationSettings settings(
            shape, {0, 0, 0}, JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, 1);
        settings.mUseManifoldReduction = reduction;
        const auto first = api.CreateAndAddBody(settings, JPH::EActivation::Activate);
        settings.mPosition = {.2, 0, 0};
        // A partially collected constraint can refer to a previously sleeping body.
        const auto second = api.CreateAndAddBody(settings, JPH::EActivation::DontActivate);
        system.LegacyReserveUpdate();
        JPH::TempAllocatorImpl scratch(system.LegacyGetUpdateScratchSize());
        std::atomic<unsigned> dispatchCalls{0};
        system.SetSimCollideBodyVsBody([&](const JPH::Body& a,
                                           const JPH::Body& b,
                                           JPH::Mat44Arg ta,
                                           JPH::Mat44Arg tb,
                                           JPH::CollideShapeSettings& settings,
                                           JPH::CollideShapeCollector& collector,
                                           const JPH::ShapeFilter& filter) {
            ++dispatchCalls;
            JPH::PhysicsSystem::sDefaultSimCollideBodyVsBody(
                a, b, ta, tb, settings, collector, filter);
            throw std::bad_alloc();
        });
        const auto error = system.Update(1.f / 60, 1, &scratch, &jobs);
        assert(dispatchCalls > 0);
        assert((error & JPH::EPhysicsUpdateError::LegacyOutOfMemory) !=
               JPH::EPhysicsUpdateError::None);
        assert(scratch.IsEmpty());
        // All worker dependencies have completed and every update lock released.
        api.RemoveBody(first);
        api.RemoveBody(second);
        api.DestroyBody(first);
        api.DestroyBody(second);
        system.SetSimCollideBodyVsBody(&JPH::PhysicsSystem::sDefaultSimCollideBodyVsBody);
    }
    // Exercise the bound beyond the tiny box fixture: a connected large island,
    // continuously-cast bodies and concurrent native jobs, with heap forbidden.
    auto& api = system.GetBodyInterface();
    JPH::RefConst<JPH::Shape> geometry = new JPH::BoxShape({1, 1, 1});
    std::vector<JPH::BodyID> chain;
    for (unsigned i = 0; i < 200; ++i) {
        JPH::BodyCreationSettings settings(
            geometry, {i * 1.9, 10, 0}, JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, 1);
        settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
        settings.mLinearVelocity = {100, 0, 0};
        chain.push_back(api.CreateAndAddBody(settings, JPH::EActivation::Activate));
        assert(!chain.back().IsInvalid());
    }
    system.LegacyReserveUpdate();
    JPH::TempAllocatorImpl bounded(system.LegacyGetUpdateScratchSize());
    {
        NativeFailureScope scope(1);
        for (unsigned step = 0; step < 10; ++step) {
            const auto error = system.Update(1.f / 60, 1, &bounded, &jobs);
            assert(error == JPH::EPhysicsUpdateError::None);
            assert(bounded.IsEmpty());
        }
        assert(nativeCalls == 0);
    }
    for (auto id : chain) {
        api.RemoveBody(id);
        api.DestroyBody(id);
    }
    std::cout
        << "PHYSICS_NATIVE_SCRATCH_BOUND_OK bodies=200 large_island=1 ccd=1 heap_requests=0\n";
    std::cout
        << "PHYSICS_NATIVE_COLLECTOR_OOM_OK reduction_and_nonreduction_partial_contacts_join_unlock=1\n";
}
void nativeAdmissionSweep() {
    unsigned admissionCalls = 0;
    {
        Physics physics;
        World world;
        actor(world, {}, false);
        const auto moving = actor(world, {.2f, 0, 0}, true);
        physics.update(world, 0);
        {
            NativeFailureScope scope(0);
            physics.update(world, 1.f / 60);
            admissionCalls = nativeCalls.load();
        }
        assert(physics.fault() == Physics::Fault::None && admissionCalls > 2);
        // After admission there must be no native heap requests, not merely
        // enough heap left to hide them. Move the collider to dirty/rebuild trees.
        NativeFailureScope scope(1);
        for (unsigned step = 0; step < 200; ++step) {
            world.get<Transform>(moving).position = {step % 2 ? 3.f : .2f, 0, 0};
            physics.update(world, 1.f / 60);
            assert(physics.fault() == Physics::Fault::None);
        }
        assert(nativeCalls == 0);
    }
    const auto baseline = LowMemory::coreBudget().usage(LowMemory::Tag::Physics);
    for (unsigned rejection = 1; rejection <= admissionCalls; ++rejection) {
        {
            Physics physics;
            World world;
            actor(world, {}, false);
            actor(world, {.2f, 0, 0}, true);
            physics.update(world, 0);
            {
                NativeFailureScope scope(rejection);
                physics.update(world, 1.f / 60);
                assert(nativeCalls >= rejection);
            }
            assert(physics.fault() == Physics::Fault::ScratchMemory ||
                   physics.fault() == Physics::Fault::NativeAdmission);
            checkStopped(physics, world, physics.fault());
            physics.reset();
            physics.update(world, 1.f / 60);
            assert(physics.fault() == Physics::Fault::None);
        }
        const auto usage = LowMemory::coreBudget().usage(LowMemory::Tag::Physics);
        assert(usage.current == baseline.current && usage.blocks == baseline.blocks);
    }
    std::cout << "PHYSICS_NATIVE_ADMISSION_OK rejected_each=" << admissionCalls
              << " native_heap_calls_200_warm_steps=0 reset_retry_no_leak=1\n";
}
} // namespace
int main() {
    LowMemory::coreBudget().logger = nullptr;
    nativeAdmissionSweep();
    nativeSyncSweep();
    nativeCollectorFailure();
    Physics physics;
    World world;
    actor(world, {}, false);
    const auto dynamic = actor(world, {.2f, 0, 0}, true);
    physics.update(world, 0);
    const auto oldPosition = world.get<Transform>(dynamic).position;
    const auto oldVelocity = world.get<RigidBody>(dynamic).linearVelocity;
    // Real native allocator rejection, but before Update takes native locks.
    const auto nativeAligned = JPH::AlignedAllocate;
    static decltype(JPH::AlignedAllocate) forwardAligned;
    forwardAligned = nativeAligned;
    JPH::AlignedAllocate = [](std::size_t bytes, std::size_t alignment) -> void* {
        if (bytes >= 1024 * 1024) {
            throw std::bad_alloc();
        }
        return forwardAligned(bytes, alignment);
    };
    unsigned beforeSteps = 0;
    physics.update(world, 1.f / 60, [&](float) { ++beforeSteps; });
    JPH::AlignedAllocate = nativeAligned;
    assert(beforeSteps == 0);
    checkStopped(physics, world, Physics::Fault::ScratchMemory);
    assert(world.get<Transform>(dynamic).position == oldPosition);
    physics.reset();
    Physics::failNextAllocation(Physics::AllocationSite::ContactAdd);
    physics.update(world, 1.f / 60);
    checkStopped(physics, world, Physics::Fault::ContactMemory);
    assert(world.get<Transform>(dynamic).position == oldPosition);
    assert(world.get<RigidBody>(dynamic).linearVelocity == oldVelocity);
    // Reset must not construct a second native world under OOM pressure.
    const auto allocate = JPH::Allocate;
    const auto reallocate = JPH::Reallocate;
    const auto aligned = JPH::AlignedAllocate;
    JPH::Allocate = [](std::size_t) -> void* { throw std::bad_alloc(); };
    JPH::Reallocate = [](void*, std::size_t, std::size_t) -> void* { throw std::bad_alloc(); };
    JPH::AlignedAllocate = [](std::size_t, std::size_t) -> void* { throw std::bad_alloc(); };
    physics.reset();
    JPH::Allocate = allocate;
    JPH::Reallocate = reallocate;
    JPH::AlignedAllocate = aligned;
    assert(physics.fault() == Physics::Fault::None);
    physics.update(world, 1.f / 60);
    assert(physics.fault() == Physics::Fault::None && !physics.collisionEvents.empty());
    Physics::failNextAllocation(Physics::AllocationSite::ContactRemove);
    world.get<Transform>(dynamic).position = {20, 0, 0};
    for (unsigned i = 0; i < 8 && physics.fault() == Physics::Fault::None; ++i) {
        physics.update(world, 1.f / 60);
    }
    checkStopped(physics, world, Physics::Fault::ContactMemory);
    physics.reset();
    world.get<Transform>(dynamic).position = {.2f, 0, 0};
    Physics::failNextAllocation(Physics::AllocationSite::EventPublication);
    physics.update(world, 1.f / 60);
    checkStopped(physics, world, Physics::Fault::EventMemory);
    physics.reset();
    physics.update(world, 1.f / 60);
    assert(physics.fault() == Physics::Fault::None);
    // Repeated fault/reset cycles must neither deadlock jobs nor retain actors.
    physics.reset();
    const auto resetBytes = LowMemory::coreBudget().usage(LowMemory::Tag::Physics).current;
    const auto resetBlocks = LowMemory::coreBudget().usage(LowMemory::Tag::Physics).blocks;
    for (unsigned i = 0; i < 50; ++i) {
        physics.reset();
        world.get<Transform>(dynamic).position = {.2f, 0, 0};
        Physics::failNextAllocation(Physics::AllocationSite::ContactAdd);
        physics.update(world, 1.f / 60);
        checkStopped(physics, world, Physics::Fault::ContactMemory);
        physics.reset();
        const auto usage = LowMemory::coreBudget().usage(LowMemory::Tag::Physics);
        assert(usage.current == resetBytes && usage.blocks == resetBlocks);
    }
    physics.reset();
    std::cout
        << "PHYSICS_CALLBACK_OOM_OK scratch admission rejection/retry; native add/remove callback fault containment; publication rejection; no-allocation native reset; 50 fault/reset cycles; stopped queries; successful resume\n";
}
