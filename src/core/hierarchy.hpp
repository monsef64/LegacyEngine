#pragma once
#include "core/components.hpp"
#include "core/ecs.hpp"
#include <unordered_set>

// Transforms remain world-space for rendering, physics and Lua. The snapshot
// carries the last parent pose so parent deltas can be applied to children.
inline Quat composeRotation(Quat a, Quat b) {
    return normalize(Quat{a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                          a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                          a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z});
}
inline Vec3 rotateVector(Quat q, Vec3 v) {
    q = normalize(q);
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = cross(u, v) * 2;
    return v + t * q.w + cross(u, t);
}
inline bool canParent(World& world, Entity child, Entity parent) {
    if (!world.alive(child) || !world.has<Transform>(child)) {
        return false;
    }
    if (parent == Entity{}) {
        return true;
    }
    if (!world.alive(parent) || !world.has<Transform>(parent)) {
        return false;
    }
    std::unordered_set<std::uint32_t> seen;
    for (Entity e = parent; world.alive(e);) {
        if (e == child || seen.size() >= 128 || !seen.insert(e.index).second) {
            return false;
        }
        const auto* link = world.tryGet<Parent>(e);
        if (!link) {
            break;
        }
        e = link->entity;
    }
    return true;
}
inline bool setParent(World& world, Entity child, Entity parent) {
    if (!canParent(world, child, parent)) {
        return false;
    }
    if (parent == Entity{}) {
        world.remove<Parent>(child);
    } else {
        world.add(child, Parent{parent, world.get<Transform>(parent)});
    }
    return true; // reparenting preserves the current world pose
}
inline Entity getParent(World& world, Entity child) {
    const auto* link = world.tryGet<Parent>(child);
    return link && world.alive(link->entity) ? link->entity : Entity{};
}
inline void updateHierarchy(World& world) {
    LowMemory::TraversalSnapshot marks(world.entitySlotCount());
    auto& status = marks.values();
    status.resize(world.entitySlotCount(), 0); // 0 unseen, 1 visiting, 2 done

    auto visit = [&](auto&& self, Entity child) -> void {
        if (status[child.index] == 2) {
            return;
        }
        auto* link = world.tryGet<Parent>(child);
        if (!link || !world.has<Transform>(child)) {
            status[child.index] = 2;
            return;
        }
        if (status[child.index] == 1) {
            world.remove<Parent>(child);
            return;
        }
        status[child.index] = 1;
        const Entity parent = link->entity;
        if (!world.alive(parent) || !world.has<Transform>(parent)) {
            world.remove<Parent>(child);
        } else {
            self(self, parent);
            // Re-fetch after recursion: removing a Parent can move its pool.
            link = world.tryGet<Parent>(child);
            if (link) {
                const Transform current = world.get<Transform>(parent), old = link->previous;
                if (current.position == old.position && current.rotation == old.rotation &&
                    current.scale == old.scale) {
                    status[child.index] = 2;
                    return;
                }
                auto& transform = world.get<Transform>(child);
                const Quat inverse{
                    -old.rotation.x, -old.rotation.y, -old.rotation.z, old.rotation.w};
                const auto ratio = [](float a, float b) {
                    return std::abs(b) > 1e-6f ? a / b : 1.0f;
                };
                const Vec3 scaling{ratio(current.scale.x, old.scale.x),
                                   ratio(current.scale.y, old.scale.y),
                                   ratio(current.scale.z, old.scale.z)};
                const Vec3 relative =
                    rotateVector(inverse, transform.position - old.position) * scaling;
                transform.position = current.position + rotateVector(current.rotation, relative);
                transform.rotation =
                    composeRotation(composeRotation(current.rotation, inverse), transform.rotation);
                transform.scale = transform.scale * scaling;
                link->previous = current;
            }
        }
        status[child.index] = 2;
    };
    world.each<Transform>([&](Entity e, Transform&) { visit(visit, e); });
}

// Inspector/editor local coordinates; ECS poses stay world-space for physics/rendering.
inline Transform localTransform(World& world, Entity entity) {
    Transform result = world.get<Transform>(entity);
    const auto parent = getParent(world, entity);
    if (parent == Entity{} || !world.has<Transform>(parent)) {
        return result;
    }
    const auto& p = world.get<Transform>(parent);
    const auto q = normalize(p.rotation);
    const Quat inverse{-q.x, -q.y, -q.z, q.w};
    auto divide = [](float a, float b) { return std::abs(b) > 1e-6f ? a / b : 0.f; };
    auto position = rotateVector(inverse, result.position - p.position);
    result.position = {divide(position.x, p.scale.x),
                       divide(position.y, p.scale.y),
                       divide(position.z, p.scale.z)};
    result.rotation = composeRotation(inverse, result.rotation);
    result.scale = {divide(result.scale.x, p.scale.x),
                    divide(result.scale.y, p.scale.y),
                    divide(result.scale.z, p.scale.z)};
    return result;
}
inline void setLocalTransform(World& world, Entity entity, Transform value) {
    const auto parent = getParent(world, entity);
    if (parent != Entity{} && world.has<Transform>(parent)) {
        const auto& p = world.get<Transform>(parent);
        value.position = p.position + rotateVector(p.rotation, value.position * p.scale);
        value.rotation = composeRotation(p.rotation, value.rotation);
        value.scale = value.scale * p.scale;
        if (auto* link = world.tryGet<Parent>(entity)) {
            link->previous = p;
        }
    }
    world.get<Transform>(entity) = value;
}

// Snapshot descendants before deleting: packed component pools may move on removal.
inline std::vector<Entity> hierarchySubtree(World& world, Entity root) {
    if (!world.alive(root)) {
        return {};
    }
    std::vector<Entity> nodes{root};
    std::unordered_set<std::uint32_t> seen{root.index};
    const auto entities = world.entities();
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        for (auto entity : entities) {
            if (getParent(world, entity) == nodes[i] && seen.insert(entity.index).second) {
                nodes.push_back(entity);
            }
        }
    }
    return nodes;
}
inline void destroyHierarchy(World& world, Entity root) {
    const auto nodes = hierarchySubtree(world, root);
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
        world.destroy(*it);
    }
}

inline void addCharacterController(World& world, Entity entity) {
    if (!world.has<Transform>(entity)) {
        world.add(entity, Transform{});
    }
    if (!world.has<Collider>(entity)) {
        Collider capsule;
        capsule.shape = ColliderShape::Capsule;
        capsule.radius = .35f;
        capsule.height = 1.1f;
        capsule.friction = 0;
        world.add(entity, capsule);
    }
    // A virtual character owns its movement and collision response; any legacy
    // rigid body on this entity would otherwise be misleading and unsimulated.
    world.remove<RigidBody>(entity);
    if (!world.has<CharacterController>(entity)) {
        world.add(entity, CharacterController{});
    }
}
inline void addFPSCamera(World& world, Entity entity) {
    if (!world.has<Transform>(entity)) {
        world.add(entity, Transform{});
    }
    if (!world.has<Camera>(entity)) {
        world.add(entity, Camera{});
    }
    if (!world.has<FPSCamera>(entity)) {
        world.add(entity, FPSCamera{});
    }
}
