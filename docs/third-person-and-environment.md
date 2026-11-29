# Third-person camera and environment/editor follow-up

## TPS Camera

Use **Create > Cameras > TPS**, or **Add Component > Cameras > TPS** on a separate
camera object. It requires Transform and Camera and cannot be added alongside
FPSCamera. Drag the player/vehicle root from Hierarchy onto **Follow target**, or parent the
camera under that root and leave the target empty. Set its Camera **Active** if
another Game camera is already active. Newly created cameras activate only when
there is no existing active camera, matching the other camera presets.

| Setting | Purpose |
| --- | --- |
| Enabled | Enable the TPS pose driver |
| Follow target | Hierarchy drag-and-drop target; Clear target returns to Transform parent |
| Lock mouse in Play | Optional native cursor lock; default false |
| Target offset | World-space offset, default `(0, 1.5, 0)` |
| Distance / min / max | Desired distance and zoom limits |
| Yaw / pitch | Orbit angles in degrees, independent of target rotation |
| Min / max pitch | Vertical orbit limits, within -89..89 degrees |
| Sensitivity | Mouse rotation sensitivity |
| Zoom speed | Metres per wheel unit |
| Smoothing | Exponential position response; zero snaps |
| Shoulder | Screen-right offset in metres; negative swaps shoulders |
| Collision radius | Minimum sphere radius for obstruction checks |

Position smoothing is checked for obstruction **after** smoothing, so pulling
in is immediate when necessary; recovering distance remains smoothed. A Jolt
sphere sweep from the look-at pivot to the requested position covers camera
radius and near-plane size. Triggers, the target hierarchy and Water surfaces
are ignored. Obstructions must have physics colliders (terrain counts). This is
not render-mesh collision: mesh-only walls need colliders. If the look-at pivot
starts inside solid geometry, the camera can collapse toward that pivot and
cannot manufacture a clear view. Choose a sensible target offset. Avoid very
large near clips or a target that is inside/behind walls.

TPS controls the world-space camera pose. Its own Transform scale is preserved;
Camera projection, viewport, shake and other camera APIs remain on the Camera
component. Camera tracking/following does not override an enabled TPS driver.
Do not put dynamic RigidBody or Bone Attachment on a driven camera. Following
self or a descendant is ignored to avoid feedback. Missing targets leave the
current camera pose unchanged. Camera state pauses with Play; Stop restores the
edit scene. Settings and target references persist and remap in hierarchy copies
and prefabs; smoothing history and obstruction distance are runtime-only.

### Script integration

Use `self.GetComponent(@camera)` for supported settings and target references. Configure
required objects through Inspector; see the [component API](components-scripting.md).

## Skybox-colored environment light

The renderer samples the decoded sky image at load/reload time and computes a
small upper-sky-weighted average. LDR samples are converted approximately to
linear light; HDR averages use bounded exposure compression. The average, Skybox
color and intensity provide colored ambient light on regular lit meshes, terrain
and terrain foliage. A sunset sky can therefore give surfaces a warm ambient
cast instead of changing only the background. An empty sky uses its color as the
ambient tint. Active Skybox fades blend this ambient contribution too.

This is a lightweight ambient approximation, **not** physical global illumination,
spherical-harmonic irradiance, local reflection probes or a sun-light extractor.
It does not generate directional shadows, rebake lightmaps, tint unlit materials,
particles or procedural water, or simulate indoor occlusion. Use a DirectionalLight
for sunset direction/shadows; existing direct lights remain independent. Existing
baked light can already contain illumination, so avoid excessive ambient intensity.
Multiple skyboxes use the first enabled active one, as the background already does.

## Vehicle steering stability

Vehicle suspension supports free pitch/roll with independent spring/damper wheel
contacts. Anti-roll strength has been removed. There is no hard upright rotation
lock or airborne world-up correction; center-of-mass offsets remain available.
See [Vehicles](vehicles.md#inspector-settings).

## Terrain and Scene selection

Terrain retains its sculpted heightfield, hills, materials and surface collision.
Outer render skirts are removed so exposed boundaries are open, plane-like edges,
not tall cube walls. Internal seam skirts are also removed; chunks now use matching
surface detail to avoid cracks. This does not flatten existing terrain.

Scene clicks now also intersect visible mesh triangles and terrain surfaces,
without requiring an extra Collider just to select them. Clicking visible child
meshes selects their enclosing empty assembly/model root; **Ctrl-click** keeps the
individual hit child. Use Hierarchy for exact selection, inactive objects, or a
broken/missing asset. Imported mesh picking uses static/bind geometry rather than
GPU-skinned animation poses; animated objects should have suitable colliders when
accurate animated picking is required. Selection is nearest-hit, not a GPU ID pass.

## Editor controls and defaults

- **Middle-drag** pans the Scene camera vertically/horizontally.
- **Shift + middle-drag** uses horizontal movement to pan and vertical movement to
  zoom. It works over Scene and does not move selected objects.
- New editor settings use **FPS limit = 0 (unlimited)** and new rendering settings
  use **VSync off**. Existing saved caps/VSync choices are preserved: set FPS limit
  to 0 in Editor Settings and disable VSync under Rendering for an existing project.
  Unfocused/background throttling remains enabled to avoid wasting resources.
- Right-click component numeric/vector/color/boolean controls for **Copy**, **Paste**
  and **Reset value**. Direct component fields reset to component defaults within
  allowed bounds; Transform scale resets to 1 and position/rotation to 0. Text
  inputs reset to empty. Non-component temporary controls fall back to zero/clamped
  zero. This complements the existing whole-component header Reset action.
- Newly created primitives, cameras, effects, imported models and prefabs appear
  about **3 metres in front of the Scene camera**, independent of its faraway orbit
  target. Primitive collision placement adjustments are bounded to about one metre.
  Very large assets/terrain still need appropriate scaling/framing.

## Manual verification

No automated tests were added or run. Compilation/shader checks do not establish
visual appearance or driving behavior. On the desktop build:

## AngelScript availability

This page describes native editor/component behavior. Typed component handles and
the supported subset of fields/commands are listed in the
[component scripting catalog](components-scripting.md). Editor tools, asset arrays
and runtime internals are not automatically reflected. See also the
[base API reference](scripting-reference.md) and [Learn AngelScript](learn-angelscript.md).
