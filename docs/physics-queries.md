# Physics, colliders, raycasts and layers

## RigidBody

Native Jolt physics integrates dynamic bodies, gravity, velocities and damping.
Use Inspector to configure mass, gravity, kinematic state and damping. A zero-mass
body is stationary. Collider shape and owning Transform determine its geometry;
concave mesh collision should be used for appropriate static environment geometry.

Luau uses `self:getComponent(RigidBody)` for velocities/settings plus addForce and
addImpulse. `self:getComponent(CharacterController)` supplies body-independent
virtual-character move/jump commands; it does not require a RigidBody component.
See [component bindings](components-scripting.md) and the [FPS example](first-person.md).
Direct `self.position`/`self.translate` edits move the Transform; they do not
constitute a force-based or collision-aware movement controller.

### Opt-in river buoyancy

Enable Float on rivers on a body to opt into native submerged-volume buoyancy on
enabled river surfaces. It is disabled by default. Verify mass, scale and water
surface placement when tuning flotation. River rendering and buoyancy are separate
features; an arbitrary decorative water mesh is not a fluid solver.

## Trigger colliders

Configure a Collider as a trigger in Inspector when overlap detection should not
physically block other bodies. Native physics retains trigger/contact information.
There are no trigger/collision callbacks exposed to Luau in the current API.

## Layers

Use **Project > Layers** for layer names and the symmetric collision matrix.
Assign each object a layer in Inspector. Disabled layer pairs do not interact
through normal physics collision filtering. Query masks and collision-matrix
settings serve different native purposes; rendering layers are not custom tags.

## Raycast component

The native Raycast component exposes its configuration through Inspector, including
its direction/range and thickness where applicable. Native collision/query services
support physics-driven features and debug views. No raycast/shape-query function or
RayHit type is currently bound to Luau. Collider handles expose settings,
not contact-query internals.

## Debugging

Enable the Game collider overlay in Debug to inspect physical shapes. Check active
objects, collider configuration, body mass and the collision matrix before assuming
a missing script callback. Validate new settings with Play/Pause/Stop and save/reopen.

## Luau availability

The current bindings include live component references,
component properties/native commands, owner hierarchy, transforms and named input. See [Learn Luau](learn-luau.md)
and the [API reference](scripting-reference.md). Native physics implementation
capabilities should not be mistaken for additional script declarations.
