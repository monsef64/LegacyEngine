# AngelScript parity additions — second pass

Compared with the final Lua snapshot
`f7213f73e710be96b6f3b1009d1fa1e2f534a918`. This inventory complements the
first-pass/multi-selection inventory in `docs/manual/lua-parity-and-multiselection.md`.
**Full historical Lua parity is not finished.** Removed gameplay UI, eval, Lua
serialization and pre-quit blocking are intentionally excluded.

## Input

All functions are in `Input::`. Existing project-action functions
`isButtonPressed`, `isButtonDown`, `isButtonReleased` and `setMouseLocked` remain.

New functions:

- `bool isKeyPressed(int code)` / `(const string &in name)`
- `bool isKeyDown(int code)` / `(const string &in name)`
- `bool isKeyReleased(int code)` / `(const string &in name)`
- `bool isMouseButtonPressed(int code)` / `(const string &in name)`
- `bool isMouseButtonDown(int code)` / `(const string &in name)`
- `bool isMouseButtonReleased(int code)` / `(const string &in name)`
- `bool isGamepadButtonPressed(int code)` / `(const string &in name)`
- `bool isGamepadButtonDown(int code)` / `(const string &in name)`
- `bool isGamepadButtonReleased(int code)` / `(const string &in name)`
  (release is an additional symmetric convenience beyond the old Lua list).
- `Vector3 getMousePosition()`, `getMouseDelta()`, `getMouseWheelDelta()`
- `float getInputAxis(const string &in negativeButton, const string &in positiveButton)`
- `Vector3 getInputVector(const string &in leftButton, const string &in rightButton, const string &in downButton, const string &in upButton)`
- `float getGamepadAxis(int axis)` / `(const string &in name)`
- `Vector3 getGamepadStick(const string &in stick = "left")`
- `bool lockCursor()`, `unlockCursor()`, `hideCursor()`, `showCursor()`,
  `isCursorVisible()`, `isCursorLocked()`

Keyboard numeric codes are SDL scancodes. Mouse buttons are 1-based (left 1,
middle 2, right 3; names also accept x1/x2). Gamepad buttons/axes use SDL names
and zero-based enum values; south/east/west/north aliases work. Two-dimensional
results use Vector3 x/y with z zero, rather than Lua tables. Mouse position is
native window pixels, not normalized Game-image coordinates. Input vectors use
project actions, normalize diagonals only when length exceeds one, and do not
multiply by delta time. Stick Y retains the native SDL sign.

Invalid codes/names and inactive gameplay return false/zero. Mouse reads also
respect mouseEnabled. Hiding the cursor is refused when gameplay input is
inactive; showing/unlocking remains available for cleanup. Capture uses the
existing focused-window lock adapter. A locked cursor cannot be made visible
without unlocking. The checker registers signatures without linking SDL; actual
state comes from the same native adapter in both editor and player.

## Inspector reference fields

Non-const, unnamespaced global `GameObject@` and all 33 registered native component
handle types are now discovered by **Inspect script fields**. Choose **Override
name**, then choose the referenced object's owner from the picker. Component
references resolve only an existing component; assigning an object without the
requested component yields null. Empty/dead references yield null.

References apply after source initialization, before Awake. Const handles,
handles-to-const, custom script classes and injected self are not exposed.
References are scene object indices plus a type string in serialized JSON,
not raw pointers/VM handles. Existing scalar/vector field encodings are unchanged.
Internal references remap on editor duplication/clipboard and prefab cloning;
same-world external references remain external, cross-world external references
clear. Undo signatures now include all authored override values (not just the
script path/enabled state). Snapshot undo and Play rollback retain references.

```angelscript
RigidBody@ body;
GameObject@ target;
void Awake()
{
    // Leave an assigned reference alone; optionally fall back to this owner.
    if (body is null) self.GetComponent(@body);
}
```

## Component creation/removal and lookup

For every registered native component `Type`:

- `bool object.AddComponent(Type@ &out component)` — call with `@typedHandle`.
  Creates native defaults only if missing; an existing component is not reset.
- `bool object.RemoveComponent(Type@ component)` — succeeds only for a live
  component belonging to that owner/world. Removal makes retained handles invalid
  while the component is absent. Native handle validity is owner-generation and
  component-presence based, not a permanent per-component incarnation ID.
- `array<GameObject@>@ Scene::findByComponent(const string &in type)`.

Add/remove share the existing 128 scene commands/tick budget and Stop guard.
Removing an AudioSource requests stop. Component dependencies, assets and desired
properties must still be configured; adding a Camera does not create a Transform
or select the camera automatically. GetComponent remains existing-component-only;
no template function syntax or per-type getters were introduced.

## Rotation and random

- New value type `Quaternion()`, copy constructor and
  `Quaternion(float x, float y, float z, float w)`; writable x/y/z/w fields.
- New `Quaternion Transform.rotation` property; reads return a copy and writes
  reject nonfinite/zero quaternions and normalize valid values.
- `RigidBody.moveRotation(const Quaternion &in rotation)` in addition to the
  Euler-degrees Vector3 overload below.
- Both globally and under `Random::`:
  `float randomFloat(float minimum, float maximum)`,
  `int randomInt(int minimum, int maximum)`, `bool randomBool()`,
  `string randomString(int length)`.
  Integer endpoints are inclusive; reversed/nonfinite ranges reject. Strings are
  non-cryptographic alphanumeric, length 0..4096. The generator is runtime-owned.
- Global `int getTextureQuality()` and `void setTextureQuality(int quality)`;
  quality 0 full / 1 half / 2 quarter / 3 eighth. The setter requires a live script
  callback. The host's existing Play lifecycle clears the override on Stop.

## Camera

Factory/selection namespace is **Cameras**, avoiding collisions between an
AngelScript type's methods and same-named namespace functions:

- `GameObject@ Cameras::create(const string &in name)` (Transform + Camera;
  selects it if there is no active camera).
- `GameObject@ Cameras::getActive()`.
- `void Cameras::setActive(GameObject@ camera)`; null clears active flags.

New methods on an existing `Camera@`:

- `void setActive()` — selects its owner, deactivating the others.
- `Vector3 worldToScreen(const Vector3 &in point) const` and
  `Vector3 screenToWorld(const Vector3 &in point) const`: normalized top-left
  viewport coordinates and normalized projection depth, using native aspect,
  projection and viewport. Invalid projections/points reject.
- `void setShake(float intensity, float seconds)`.
- `void setViewport(float x, float y, float width, float height)` atomically
  validates the complete normalized viewport.
- `void lookAt(GameObject@ target)` / `(const Vector3 &in target)` — one-shot aim.
- `void trackTarget(GameObject@ target)` / `(const Vector3 &in target)` — continuous
  aim. Named trackTarget to avoid the existing setTarget entity-reference setter.
- `void setFollowTarget(GameObject@ target, const Vector3 &in offset)` /
  `(const Vector3 &in target, const Vector3 &in offset)` — continuous follow/aim.
  Null object target cancels tracking/following. Self/cross-world/dead targets reject.

FOV, orthographic mode, clips and pose remain available through existing validated
fields and the owner's Transform. They are not duplicated as every Lua alias.

## Native command additions

See the generated component reference for full parameter declarations.

| Type | New commands in this second pass |
| --- | --- |
| AudioSource | `setVolume(float)`, `setPitch(float)`, `setPan(float)`, `setDistance(float)`, `spatialBlend(float)`, `setSpatialBlend(float)` return the native clamped float; `setLooping(bool)` returns bool; `mute()`, `unmute()`. Nonfinite values reject. |
| Animation | `reset()`, `playClip(const string &in path)`; .leanim paths only; uses the native bounded asynchronous command queue. |
| FPSCamera | `setIsFreecam(bool)`, `getIsFreecam() const`, `linkToCharacter(CharacterController@ controller, const Vector3 &in offset)`; validates owner/world/parenting and uses a local eye offset. |
| RigidBody | `stop()` clears velocities/force/impulse; `movePosition(const Vector3 &in position)` teleports; `moveRotation(const Vector3 &in degrees)` and Quaternion overload. |
| MeshRenderer | `setMaterial(string)` clears overrides; `resetMaterialOverrides()`; `setMaterialColor(Vector3)`, `setMaterialTexture(string)`, `setMaterialNormalMap(string)`, `setMaterialShader(string)`, `setMaterialNormalStrength(float)`, `setMaterialTiling(float,float)`, `setMaterialAlpha(float)`, `setMaterialSpecular(float)`. Material edits validate a candidate atomically and set the appropriate instance override bits, never the shared asset. Empty texture paths clear. |
| Skybox | `setType(string)` accepts HDR/Cubemap/Textures; `setHDR(string)`, `setCubemap(string)`, `setFace(string,string)`, `setTextures(string,string,string,string,string,string)` in right/left/top/bottom/front/back order. `fadeTo(Skybox@ destination,float speed)` uses the existing bounded native sky transition/renderer path. |
| Raycast | `RayHit@ castNearest() const`, `array<RayHit@>@ castAll() const`, `setLayers(const array<string> &in names)`; named layers validate atomically. `castNearest` replaces Lua cast because cast is an AngelScript keyword. Uses the existing native Line/LineOfSight/Sphere component query implementation in editor and player. Arrays capped at 1024. |
| RayHit | Read-only `gameObject`, `collider`, `transform` handles, in addition to existing point/normal/distance/getObject. Dead/removed native targets resolve null. |
| Recoil | `playSequence()`, `setSequence(const array<float> &in times,const array<float> &in strengths)`; equal array sizes, at most 256 keys, validated using the native Recoil parser before changing the sequence and stopping playback. |

Material shader names: Diffuse, Diffuse Bumped (also Bumped Diffuse), Diffuse
Transparent, Diffuse Reflection, Stochastic Texture Sampling. Existing native
material/skybox path/range constraints apply.

## Levels

- `bool Levels::unload(const string &in name = "")`.
- `bool Levels::restart()` reloads the current level through the same staged load.
- `void LevelLoaded(string name)` — destination notification after scripts start.
- `void LevelFailedToLoad(string name, string error)` — current scripts are notified
  when the host consumes a load failure; the current world remains active.

Level callback parameters must be string **values**, not reference parameters.
They use the normal script execution budget/suspension path. Native hosts publish
notifications for staged transitions, not editor-only scene operations while stopped.
No pre-quit callbacks or source evaluation were restored.

## Validation and limits

Runtime/checker builds and manual compile-only script exercises cover the new
registrations. `docs/manual/script-parity-native.cpp` preserves a manual native walkthrough:
reference discovery/resolution before Awake, velocity mutation, random invocation,
unbound input neutrality, both level callbacks and JSON reference save/reload.
It prints observations, has no assertions and is not an automated test target.
Desktop input/gizmo interaction, Windows, actual OpenGL camera/sky fading and
end-to-end level transitions still require manual verification.

## Still unfinished — do not claim complete parity

- Screen/Game platform properties, resolution/screenshot/URL/focus notifications.
- Sandboxed File APIs and typed Game save/load convenience methods (bounded
  string SaveData already exists).
- Event argument payloads and waits for component event tokens (named no-payload
  events and time waits already exist).
- Remaining convenience aliases, full native field-handler comparison, and
  scripting asset-type aliases. Broad existing field support is not proof that
  every dynamically registered Lua field is covered.

The full request remains open until these are implemented/audited. Removed
systems remain intentionally excluded rather than silently reintroduced.
