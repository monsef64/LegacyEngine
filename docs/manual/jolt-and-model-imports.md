# Jolt migration and restricted model imports

## Scope

The engine remains **OpenGL 3.3**. FSR 3 integration, Rendering controls and script
APIs are deliberately deferred until a compatible renderer/temporal pipeline exists;
no placeholder FSR controls are added.

## Physics behavior

- Fixed 60 Hz simulation, bounded frame catch-up and interpolated render poses.
- Static, dynamic, mass-zero and kinematic bodies; gravity, friction, restitution,
  damping, velocity changes, forces and impulses. Game-written pose changes teleport
  only changed position coordinates, preserving interpolation on untouched axes.
- Body/component add/remove, object activity, asset-root changes, reset and destruction
  synchronize with the solver. Invalid component values are excluded. Failed shape
  construction reports an error and waits for changed settings/model revision.
- Box, Sphere and Capsule use Jolt primitives. Cone uses a 32-sided convex cone;
  triangle-mesh colliders preserve actual triangles, concavity and holes. Meshes
  remain static even when a RigidBody is present, with no silent convex/box fallback.
- CharacterController is simulated with Jolt `CharacterVirtual`, independently of
  the ECS RigidBody component. Its virtual capsule handles fixed-step gravity,
  collision response, walkable slopes and 0.4m stair steps; no inner rigid body is
  created, so ordinary rigid-body queries/contact events do not report the character.
- Collision/trigger enter/stay/exit events are per entity pair, emitted in both
  directions. Sleeping cached solid contacts are retained as gameplay contacts;
  structural/static-pose/material changes wake moving bodies. Explicit shape queries
  also detect stationary primitive triggers against stationary colliders.
- Concave mesh sensors can query convex primitives; **concave mesh-vs-mesh overlap
  is not supported by Jolt's narrow phase**. Use primitive trigger volumes for that
  case. Static mesh-vs-mesh solid contact is not simulated.
- Ray queries use the Jolt broad/narrow phase, honor the caller filter and return
  nearest-first results, with one nearest hit per entity for raycastAll. Starting
  inside a convex collider does not count as an entry hit. Sphere/box overlap queries
  use actual geometry rather than an AABB or convex replacement for mesh colliders.
- Jolt simulation jobs use a bounded worker pool; contact callbacks serialize writes
  to their contact maps, while ECS synchronization and event publication remain on
  the main thread after the solver joins. Current capacity
  is 16,384 bodies/contact constraints and 65,536 candidate body pairs. Overflow
  reports an error. Jolt memory allocation/type registration are initialized once
  and shared across Physics instances, including reset operations.

## Model imports

Assimp is built with **OBJ and glTF importers only**. Source conversion accepts
`.obj`, `.gltf` and `.glb`, including glTF skeletal animation channels, skin weights,
multiple meshes/materials and animation wrappers. Existing baked `.lemesh` assets
from other formats remain readable without the original importer. Morph/vertex
animation remains unsupported; source conversion reports an error rather than
claiming successful skeletal-only conversion of that data.

File-dialog labels match the restricted formats. Other arbitrary files may still
be copied as generic project assets; they are not converted as models. Cached
Assimp importer options from older configurations are disabled explicitly so that
reconfiguring an existing build does not retain extra format implementations.

## Inspector

**Add Component → Collider → Box / Sphere / Capsule / Cone / Mesh** creates one
Collider with that shape selected. A missing Transform is added. The submenu is
disabled when a Collider already exists, since shapes share one ECS component.
Change an existing shape in its Collider Inspector instead. Component Reset still
restores the default Box collider values.

## Manual verification checklist

The CPU physics validator covers rigidbody-free character movement over a floor,
stairs and a ramp, plus commanded jumping. Before merging/releasing, verify on Linux
and Windows MinGW-w64 with representative existing projects:

Graphical/physics runtime behavior, solver tuning and Windows compatibility require
manual verification; a successful headless compile/link alone does not establish
runtime correctness or a measured performance gain.

## Current scripting scope

For current scripting checks, use [Luau verification](luau.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
