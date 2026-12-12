// Real Jolt CPU query/event lifecycle, no renderer/context.
// clang-format off
#include <Jolt/Jolt.h>
#include <Jolt/Core/Memory.h>
// clang-format on
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include "memory/budget.hpp"
#include "physics/physics.hpp"
#include "project/project_io.hpp"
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

    // CharacterController is a Jolt CharacterVirtual and owns no RigidBody.
    World characterWorld;
    const auto ground = characterWorld.create();
    characterWorld.add(ground, Transform{{0, -.5f, 0}});
    Collider groundCollider;
    groundCollider.size = {24, 1, 32};
    characterWorld.add(ground, groundCollider);
    for (int step = 0; step < 3; ++step) {
        const float height = .2f * (step + 1);
        const auto stair = characterWorld.create();
        characterWorld.add(stair, Transform{{0, height * .5f, 1.5f - float(step)}});
        Collider collider;
        collider.size = {4, height, 1};
        characterWorld.add(stair, collider);
    }
    const auto ramp = characterWorld.create();
    Transform rampTransform;
    rampTransform.position = {0, 1, -11};
    rampTransform.rotation = axisAngle({1, 0, 0}, radians(10.f));
    characterWorld.add(ramp, rampTransform);
    Collider rampCollider;
    rampCollider.size = {4, .2f, 8};
    characterWorld.add(ramp, rampCollider);

    const auto player = characterWorld.create();
    characterWorld.add(player, Transform{{0, .9f, 3.5f}});
    characterWorld.add(player, RigidBody{}); // Legacy scenes are converted on attachment.
    addCharacterController(characterWorld, player);
    assert(characterWorld.has<CharacterController>(player));
    assert(characterWorld.has<Collider>(player));
    assert(!characterWorld.has<RigidBody>(player));
    auto& controller = characterWorld.get<CharacterController>(player);

    World settingsWorld;
    const auto settingsEntity = settingsWorld.create();
    settingsWorld.add(settingsEntity, Transform{});
    addCharacterController(settingsWorld, settingsEntity);
    auto& savedSettings = settingsWorld.get<CharacterController>(settingsEntity);
    savedSettings.speed = 6.75f;
    savedSettings.sprintMultiplier = 2.4f;
    savedSettings.jumpSpeed = 7.25f;
    savedSettings.groundProbe = .23f;
    savedSettings.canMove = false;
    savedSettings.canJump = true;
    savedSettings.canSprint = false;
    const ProjectIO::Meshes meshes{};
    const auto serializedSettings =
        ProjectIO::encode(settingsWorld, "", OrbitCamera{}, meshes);
    ProjectIO::Loaded loadedSettings;
    ProjectIO::decode(serializedSettings, loadedSettings, meshes);
    const auto loadedEntities = loadedSettings.world.entities();
    assert(loadedEntities.size() == 1);
    const auto& restored = loadedSettings.world.get<CharacterController>(loadedEntities.front());
    assert(restored.speed == savedSettings.speed);
    assert(restored.sprintMultiplier == savedSettings.sprintMultiplier);
    assert(restored.jumpSpeed == savedSettings.jumpSpeed);
    assert(restored.groundProbe == savedSettings.groundProbe);
    assert(!restored.canMove && restored.canJump && !restored.canSprint);
    for (int i = 0; i < 60; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
    }
    assert(controller.isGrounded);

    controller.movement = {0, 0, -1};
    float highestWalkingPosition = characterWorld.get<Transform>(player).position.y;
    for (int i = 0; i < 90; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
        highestWalkingPosition =
            std::max(highestWalkingPosition, characterWorld.get<Transform>(player).position.y);
        assert(controller.isMoving && !controller.isSprinting);
        assert(!controller.isJumping);
    }
    assert(highestWalkingPosition < 1.75f);
    assert(characterWorld.get<Transform>(player).position.z < -2.f);

    float highestWalkRampPosition = characterWorld.get<Transform>(player).position.y;
    for (int i = 0; i < 130; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
        const auto& pose = characterWorld.get<Transform>(player);
        if (pose.position.z < -6.f && pose.position.z > -16.f) {
            highestWalkRampPosition = std::max(highestWalkRampPosition, pose.position.y);
        }
        assert(controller.isMoving && !controller.isSprinting);
        assert(!controller.isJumping);
    }
    assert(highestWalkRampPosition < 3.25f);
    assert(characterWorld.get<Transform>(player).position.z < -12.f);

    auto teleportedPose = characterWorld.get<Transform>(player);
    teleportedPose.position = {0, .9f, 3.5f};
    characterWorld.get<Transform>(player) = teleportedPose;
    physics.update(characterWorld,
                   0); // Refresh the virtual character after a script/editor teleport.
    controller.sprintRequested = true;
    float highestStairSprint = teleportedPose.position.y;
    for (int i = 0; i < 45; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
        const auto& pose = characterWorld.get<Transform>(player);
        highestStairSprint = std::max(highestStairSprint, pose.position.y);
        assert(controller.isMoving && controller.isSprinting);
        assert(!controller.isJumping);
    }
    assert(characterWorld.get<Transform>(player).position.z < -1.5f);
    assert(highestStairSprint < 1.75f);

    float highestSprintPosition = characterWorld.get<Transform>(player).position.y;
    for (int i = 0; i < 100; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
        const auto& pose = characterWorld.get<Transform>(player);
        if (pose.position.z < -6.f && pose.position.z > -16.f) {
            highestSprintPosition = std::max(highestSprintPosition, pose.position.y);
        }
        assert(controller.isMoving && controller.isSprinting);
        assert(!controller.isJumping);
    }
    assert(highestSprintPosition < 3.25f);
    assert(characterWorld.get<Transform>(player).position.z < -14.f);

    controller.movement = {};
    controller.sprintRequested = false;
    for (int i = 0; i < 120 && !controller.isGrounded; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
    }
    assert(controller.isGrounded);
    controller.canMove = false;
    controller.movement = {1, 0, 0};
    const float stoppedX = characterWorld.get<Transform>(player).position.x;
    for (int i = 0; i < 10; ++i) {
        physics.update(characterWorld, 1.f / 60.f);
        assert(!controller.isMoving && !controller.isSprinting);
    }
    assert(std::abs(characterWorld.get<Transform>(player).position.x - stoppedX) < .001f);
    controller.canMove = true;
    controller.movement = {};
    controller.jumpRequested = true;
    physics.update(characterWorld, 1.f / 60.f);
    assert(controller.isJumping);

    std::cout
        << "PHYSICS_RUNTIME_OK 20000 closest/filtered ray queries without Jolt allocation; nearest-hit parity; trigger lifecycle; rigidbody-free virtual character walking/sprinting stairs and ramp, plus commanded jump\n";
}
