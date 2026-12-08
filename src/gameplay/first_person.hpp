#pragma once
#include "core/hierarchy.hpp"
#include "editor/rotation_editor.hpp"
#include "input/input.hpp"
#include "physics/physics.hpp"
#include "project/layers.hpp"
#include "terrain/terrain.hpp"

inline void updateCharacterControllers(World& world, Physics& physics) {
    world.each<CharacterController, Transform, RigidBody, Collider>([&](Entity e,
                                                                        CharacterController& c,
                                                                        Transform& t,
                                                                        RigidBody& body,
                                                                        Collider& collider) {
        if (!isActive(world, e)) {
            return;
        }
        const float halfHeight =
            collider.shape == ColliderShape::Capsule
                ? (collider.height * .5f + collider.radius) * std::abs(t.scale.y)
            : collider.shape == ColliderShape::Sphere ? collider.radius * std::abs(t.scale.y)
                                                      : collider.size.y * .5f * std::abs(t.scale.y);
        if (halfHeight <= .001f || !std::isfinite(halfHeight)) {
            c.isGrounded = false;
            c.groundSlopeVelocity = 0;
            return;
        }
        const Vec3 origin = t.position + rotateVector(t.rotation, collider.center * t.scale);
        const bool wasGrounded = c.isGrounded;
        if (body.linearVelocity.y <= 0) {
            c.jumpAscending = false;
        }
        auto solidSupport = [&](Entity target) {
            const auto* solid = world.tryGet<Collider>(target);
            const auto* terrain = world.tryGet<Terrain>(target);
            return target != e && ((solid && !solid->isTrigger) || (terrain && terrain->data)) &&
                   LayerSettings::collide(LayerSettings::effective(world, e),
                                          LayerSettings::effective(world, target));
        };
        const float radius =
            std::max(.02f,
                     collider.shape == ColliderShape::Box
                         ? .5f * std::min(std::abs(collider.size.x * t.scale.x),
                                          std::abs(collider.size.z * t.scale.z))
                         : collider.radius * std::max(std::abs(t.scale.x), std::abs(t.scale.z)));
        RayHit groundHit;
        bool supported = false;
        auto consider = [&](const RayHit& hit) {
            // Ignore riser/wall contacts instead of using them as a floor.
            if (hit.normal.y >= .642788f && (!supported || hit.distance < groundHit.distance)) {
                groundHit = hit;
                supported = true;
            }
        };
        // Sweep a slightly inset foot sphere. It sees tread edges missed by a
        // centre ray; the inset avoids classifying side contacts as support.
        const float footRadius = std::min(radius, halfHeight) * .9f;
        const float inset = std::min(radius, halfHeight) - footRadius + .03f;
        RayHit hit;
        if (physics.sphereCast({origin + Vec3{0, -halfHeight + footRadius + inset, 0}, {0, -1, 0}},
                               c.groundProbe + inset,
                               footRadius,
                               hit,
                               solidSupport)) {
            hit.distance += halfHeight - inset;
            consider(hit);
        }
        // A nearest sphere hit may be a vertical riser. Five short rays still
        // find walkable support on either tread without accepting the wall.
        for (const auto offset : {Vec3{},
                                  Vec3{radius * .6f, 0, 0},
                                  Vec3{-radius * .6f, 0, 0},
                                  Vec3{0, 0, radius * .6f},
                                  Vec3{0, 0, -radius * .6f}}) {
            float extent = halfHeight;
            if (collider.shape != ColliderShape::Box) {
                const float rounded = std::min(radius, halfHeight);
                const float horizontal2 = dot(offset, offset);
                extent = halfHeight - rounded +
                         std::sqrt(std::max(0.f, rounded * rounded - horizontal2));
            }
            if (physics.raycast(
                    {origin + offset, {0, -1, 0}}, extent + c.groundProbe, hit, solidSupport)) {
                hit.distance += halfHeight - extent;
                consider(hit);
            }
        }
        const auto* supportBody = supported ? world.tryGet<RigidBody>(groundHit.entity) : nullptr;
        const float supportY = supportBody ? supportBody->linearVelocity.y : 0.f;
        const bool touching = supported && groundHit.distance <= halfHeight + .04f;
        Vec3 direction = rotateVector(t.rotation, c.movement);
        direction.y = 0;
        const float length = std::sqrt(dot(direction, direction));
        if (length > 1) {
            direction = direction * (1 / length);
        }
        c.isMoving = c.canMove && dot(direction, direction) > 1e-6f;
        c.isSprinting = c.isMoving && c.canSprint && c.sprintRequested;
        const float speed = c.speed * (c.isSprinting ? c.sprintMultiplier : 1);
        body.linearVelocity.x = c.isMoving ? direction.x * speed : 0;
        body.linearVelocity.z = c.isMoving ? direction.z * speed : 0;
        const float slopeY = supported ? -(groundHit.normal.x * body.linearVelocity.x +
                                           groundHit.normal.z * body.linearVelocity.z) /
                                             groundHit.normal.y
                                       : 0.f;
        const float relativeY = body.linearVelocity.y - supportY;
        // Keep slope ascent tangent to the floor, not a ballistic jump. A
        // bounded contact lift is cancelled against the expected slope speed;
        // commanded jumps and larger external launches remain untouched.
        const float contactLimit = std::max(1.5f, std::abs(slopeY) + .75f);
        const bool contactMotion =
            touching && !c.jumpAscending && relativeY <= contactLimit && relativeY >= -2.f;
        if (contactMotion && (wasGrounded || relativeY <= .75f)) {
            body.linearVelocity.y = supportY + slopeY;
        }
        if (!supported && wasGrounded && !c.jumpAscending && c.groundSlopeVelocity > 0 &&
            body.linearVelocity.y > 0 && body.linearVelocity.y <= c.groundSlopeVelocity + .75f) {
            body.linearVelocity.y = std::max(0.f, body.linearVelocity.y - c.groundSlopeVelocity);
        }
        c.groundSlopeVelocity = contactMotion ? std::max(0.f, slopeY) : 0.f;
        c.isGrounded = supported && !c.jumpAscending &&
                       body.linearVelocity.y - supportY <= std::max(.1f, slopeY + .15f);
        if (c.jumpRequested && c.canJump && c.isGrounded) {
            body.linearVelocity.y = c.jumpSpeed;
            c.isGrounded = false;
            c.jumpAscending = true;
            c.groundSlopeVelocity = 0;
        }
        c.jumpRequested = false;
        c.isJumping = !c.isGrounded && body.linearVelocity.y > 0;
        body.angularVelocity = {};
    });
}
inline void updateFPSCameras(World& world, float dt, InputState& input) {
    world.each<FPSCamera, Camera, Transform>(
        [&](Entity e, FPSCamera& fps, Camera& camera, Transform&) {
            if (!isActive(world, e) || !camera.active || world.has<TPSCamera>(e)) {
                return;
            }
            auto local = localTransform(world, e);
            const Entity parent = getParent(world, e);
            const bool looking =
                input.enabled && input.mouseEnabled && fps.mouseLook &&
                (input.mouseLocked || (parent == Entity{} && input.mouse[SDL_BUTTON_RIGHT]));
            if (looking) {
                const Vec3 forward = rotateVector(local.rotation, {0, 0, -1});
                float pitch = std::asin(std::clamp(forward.y, -1.f, 1.f)) * 180 / kPi;
                float yaw = std::atan2(-forward.x, -forward.z) * 180 / kPi;
                pitch = std::clamp(pitch - input.dy * fps.sensitivity, -89.f, 89.f);
                const float delta = -input.dx * fps.sensitivity;
                if (parent != Entity{} && world.has<CharacterController>(parent)) {
                    auto& character = world.get<Transform>(parent);
                    character.rotation = composeRotation(
                        character.rotation, axisAngle({0, 1, 0}, radians(yaw + delta)));
                    updateHierarchy(world);
                    local = localTransform(world, e);
                    yaw = 0;
                } else {
                    yaw += delta;
                }
                local.rotation = rotationFromEuler({pitch, yaw, 0});
            }
            if (parent == Entity{} && fps.isFreecam && input.enabled) {
                Vec3 direction{
                    float(input.keys[SDL_SCANCODE_D]) - float(input.keys[SDL_SCANCODE_A]),
                    float(input.keys[SDL_SCANCODE_E]) - float(input.keys[SDL_SCANCODE_Q]),
                    float(input.keys[SDL_SCANCODE_S]) - float(input.keys[SDL_SCANCODE_W])};
                const float length = std::sqrt(dot(direction, direction));
                if (length > 1) {
                    direction = direction * (1 / length);
                }
                local.position =
                    local.position + rotateVector(local.rotation, direction) * (fps.speed * dt);
            }
            setLocalTransform(world, e, local);
        });
}
