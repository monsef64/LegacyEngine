#pragma once
#include "core/components.hpp"
#include "core/ecs.hpp"
#include "core/hierarchy.hpp"
#include "physics/vehicle_visuals.hpp"

// Object type IDs match the legacy Create menu: -1 none; 0 empty; 1..4 solids;
// 5 camera; 6 audio; 7..9 lights; 10 plane; 11 skybox; 12 character; 13 FPS
// camera; 14 raycast; 15 particles; 16 laser; 17 shafts; 18 terrain; 19 clouds;
// 20 fog; 21 river; 22 vehicle; 23 water; 24 TPS camera.
inline constexpr int editorObjectTypeCount = 25;
inline bool validEditorObjectType(int item) {
    return item >= 0 && item < editorObjectTypeCount;
}
inline Entity createLevelObject(World& world,
                                const char* name,
                                Vec3 position,
                                MeshHandle mesh = {},
                                ColliderShape shape = ColliderShape::Box,
                                bool empty = false) {
    const Entity e = world.create();
    world.add(e, ObjectName{name});
    world.add(e, Transform{position});
    if (!empty) {
        world.add(e, MeshRenderer{mesh});
        Collider collider;
        collider.shape = shape;
        world.add(e, collider);
    }
    return e;
}

inline Entity createEditorObject(World& world,
                                 int item,
                                 Vec3 position,
                                 MeshHandle cube,
                                 MeshHandle sphere,
                                 MeshHandle capsule,
                                 MeshHandle cone,
                                 MeshHandle plane) {
    static const char* names[]{"Empty GameObject",
                               "Capsule",
                               "Cone",
                               "Cube",
                               "Sphere",
                               "Camera",
                               "Audio Source",
                               "Directional Light",
                               "Point Light",
                               "Spot Light",
                               "Plane",
                               "Skybox",
                               "Character Controller",
                               "FPS Camera",
                               "Raycast",
                               "Particles",
                               "Laser",
                               "LightShafts",
                               "Terrain",
                               "Clouds",
                               "Fog",
                               "River",
                               "Vehicle",
                               "Water",
                               "TPS Camera"};
    static_assert(sizeof(names) / sizeof(names[0]) == editorObjectTypeCount);
    if (!validEditorObjectType(item)) {
        return {};
    }
    const MeshHandle meshes[]{MeshHandle{}, capsule, cone, cube, sphere};
    const ColliderShape shapes[]{ColliderShape::Box,
                                 ColliderShape::Capsule,
                                 ColliderShape::Cone,
                                 ColliderShape::Box,
                                 ColliderShape::Sphere};
    auto entity = createLevelObject(world,
                                    names[item],
                                    position,
                                    item > 0 && item < 5 ? meshes[item] : MeshHandle{},
                                    item > 0 && item < 5 ? shapes[item] : ColliderShape::Box,
                                    item == 0 || item >= 5);
    if (item == 24) {
        world.add(entity, TPSCamera{});
    }
    if (item == 23) {
        world.add(entity, Water{});
        world.add(entity, MeshRenderer{plane});
    }
    if (item == 22) {
        RigidBody rb;
        rb.mass = 1000;
        Collider c;
        c.size = {1.8f, .6f, 4.f};
        world.add(entity, rb);
        world.add(entity, c);
        world.add(entity, Vehicle{});
        // Keep the physics root at unit scale. Only the visible child is scaled.
        auto visual =
            createLevelObject(world, "Chassis visual", position, {}, ColliderShape::Box, true);
        world.add(visual, MeshRenderer{cube, {.25f, .4f, .65f}});
        world.get<Transform>(visual).scale = c.size;
        setParent(world, visual, entity);
        Vehicles::createWheelMeshes(world, entity, sphere);
    }
    if (item == 19) {
        world.get<Transform>(entity).position.y += 20;
        world.add(entity, CloudSystem{});
    }
    if (item == 20) {
        world.add(entity, Fog{});
    }
    if (item == 21) {
        world.add(entity, River{});
    }
    if (item == 18) {
        world.add(entity, Terrain{});
    }
    if (item == 17) {
        world.add(entity, LightShafts{});
    }
    if (item == 16) {
        world.add(entity, Laser{});
    }
    if (item == 15) {
        world.add(entity, ParticleSystem{});
    }
    if (item == 14) {
        world.add(entity, Raycast{});
    }
    if (item == 12) {
        addCharacterController(world, entity);
    }
    if (item == 13) {
        addFPSCamera(world, entity);
    }
    if (item == 5 || item == 13 || item == 24) {
        Camera camera;
        bool found = false;
        world.each<Camera>([&](Entity, const Camera& c) { found |= c.active; });
        camera.active = !found;
        world.add(entity, camera);
        world.add(entity, AudioListener{});
    }
    if (item == 6) {
        world.add(entity, AudioSource{});
    }
    if (item == 7) {
        world.add(entity, DirectionalLight{});
    }
    if (item == 8) {
        world.add(entity, PointLight{});
    }
    if (item == 9) {
        world.add(entity, SpotLight{});
    }
    if (item == 10) {
        world.add(entity, MeshRenderer{plane});
        Collider collider;
        collider.size = {16, .1f, 16};
        collider.center = {0, -.05f, 0};
        world.add(entity, collider);
    }
    if (item == 11) {
        world.add(entity, Skybox{});
    }
    return entity;
}
