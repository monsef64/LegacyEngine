# AngelScript API reference

<div class="api-hero" markdown="1">

**BUILD GAMEPLAY, NOT ENGINE PLUMBING**

One reference for object handles, native components, callbacks and gameplay
services. Start with the small example below, then expand only the component you
need. Every declaration describes an implemented engine binding—not a hypothetical
class-based API.

[Quick start](#quick-start) · [Callbacks](#callbacks) · [GameObject](#gameobject) ·
[Components](#components) · [Services](#gameplay-services) · [Limits](#limits-and-errors)

</div>

## Quick start

Attach a project-relative `.as` asset through **Inspector → AngelScript**. Add the
native components in Inspector first; a script attachment owns an isolated module,
even when multiple objects use the same source file.

```angelscript
CharacterController@ controller;

void Awake()
{
    self.GetComponent(@controller);
}

void FixedUpdate(float dt)
{
    if (controller is null || !controller.isValid()) return;

    Vector3 intent;
    if (Input::isButtonDown("MoveForward")) intent.z = -1.0f;
    controller.move(intent, Input::isButtonDown("Sprint"));
    if (Input::isButtonPressed("Jump")) controller.jump();
}
```

Define MoveForward, Sprint and Jump in **Project → Input Settings**. This example
needs a CharacterController, upright capsule Collider, positive-mass dynamic
RigidBody and gravity. The controller takes local unit intent—**do not multiply it
by dt**. Submit zero intent when idle. Follow the [complete FPS setup](first-person.md)
for the child Camera/FPSCamera and native mouse look.

> **Handle syntax:** `@` means a managed reference. Use `@a = b` to assign a handle
> and `object.member` to access members. `GetComponent(@typedHandle)` selects the
> native type from the output variable; `GetComponent<T>()` is not supported.

New to the language? Read [Learn AngelScript](learn-angelscript.md). For attaching,
saving and exporting scripts, see the [integration guide](scripting.md).

## Globals

| Declaration | Purpose |
| --- | --- |
| `GameObject@ self` | Injected owner, assigned before Awake; do not redeclare it |
| `void print(const string &in text)` | Bounded Console / engine-log output |

Module globals retain runtime values between callbacks; local variables belong to
one invocation. `self` is unavailable during global initialization. Supported
non-const globals can receive explicit [Inspector overrides](#inspector-fields),
but live VM state is not serialized.

## Callbacks

### Lifecycle callbacks

Optional, case-sensitive global functions. All return `void`; use exactly the
listed parameters. Names have **no `on` prefix**.

| Declaration | Timing |
| --- | --- |
| `void Awake()` | First active load, after globals, self and field overrides are initialized |
| `void Start()` | Once after Awake, before ordinary Update / FixedUpdate |
| `void Update(float dt)` | Each playing frame; dt is capped simulation time in seconds |
| `void FixedUpdate(float dt)` | Before a native fixed physics step |
| `void Destroy()` | Stop, attachment removal/replacement, or deferred owner removal, unless failed |

Inactive owners defer loading. If Awake deactivates its owner, Start waits for
reactivation without repeating Awake. Pause/inactivity freezes ordinary callbacks.
Disabling/restarting an attachment creates a new module; Stop/Play resets globals.
An attachment stopped by an execution error does not run Destroy.

### Contact, mouse and playback callbacks

| Family | Optional declarations |
| --- | --- |
| Solid contacts | `void CollisionEnter(GameObject@ other)`, `void CollisionStay(GameObject@ other)`, `void CollisionExit(GameObject@ other)` |
| Trigger contacts | `void TriggerEnter(GameObject@ other)`, `void TriggerStay(GameObject@ other)`, `void TriggerExit(GameObject@ other)` |
| Collider picking | `void MouseEnter()`, `void MouseOver()`, `void MouseExit()`, `void MouseDown()`, `void MouseUp()` |
| AudioSource | `void AudioStarted()`, `void AudioFinished()`, `void AudioPaused()`, `void AudioResumed()`, `void AudioStopped()` |
| Animation | `void AnimationFinished()`, `void AnimationRestarted()`, `void AnimationStopped()`, `void AnimationStarted()`, `void AnimationPaused()`, `void AnimationResumed()` |

Notifications target the receiving object's attachment, not its parents. A contact's
`other` may already be destroyed: check `isAlive()`. Picking uses the active Camera
and nearest physics collider inside the Game image; Down/Up are left-button edges
on the current hovered object, not pointer capture. Locked input picks the center.
Playback notifications sample native counters rather than an ordered audio timeline.
See [notification timing and limits](gameplay-scripting.md#native-notifications).

## Vector3

A copyable value with writable `float x`, `y`, `z` fields.

| Syntax | Result |
| --- | --- |
| `Vector3()` | Zero vector |
| `Vector3(float x, float y, float z)` | Construct from coordinates |
| `Vector3(other)` | Copy a vector |
| `a + b`, `a - b` | Vector addition / subtraction |
| `v * scalar` | Scale a vector; `scalar * v` is not bound |
| `float length() const` | Magnitude |
| `Vector3 normalized() const` | Normalized copy |

Vector properties return **copies**. Read, modify and write the complete value back:

```angelscript
void Start()
{
    Vector3 position = self.position;
    position.y = position.y + 1.0f;
    self.position = position;
}
```

This is direct Transform editing, not collision-aware movement. Use the native
CharacterController for characters.

## GameObject

A reference-counted handle with no script-side constructor. Keeping a handle does
**not** keep its native entity alive; generation checks prevent access to reused
entity slots.

### Transform, identity and activity

| Declaration | Behavior |
| --- | --- |
| `bool isAlive() const` | Original entity still exists |
| `Vector3 position` | Read / write stored Transform position; reads return a copy |
| `Vector3 scale` | Read / write stored Transform scale; reads return a copy |
| `void translate(float x, float y, float z)` | Add directly to the stored position |
| `void rotate(float x, float y, float z)` | Local rotation delta in degrees, composed Y-X-Z |
| `string getName() const` | Read the object name |
| `void setName(const string &in name)` | Set a name up to 1024 bytes, without embedded NUL |
| `bool isActive() const` | Effective activity, including parent activity |
| `void setActive(bool active)` | Change owner activity; deactivating self pauses its callbacks |
| `int getLayer() const` | Read object layer |
| `void setLayer(int layer)` | Set layer index, 0–31 |

Transform operations require a Transform and finite values with absolute magnitude
at most 1,000,000. Property syntax is backed by registered `get_position`,
`set_position`, `get_scale` and `set_scale` accessors. A deactivated object cannot
reactivate itself from an Update that no longer runs; another active object or
native/editor code must reactivate it.

### Hierarchy, components and lifetime

| Declaration | Behavior |
| --- | --- |
| `GameObject@ getParent() const` | Parent handle, or null |
| `int childCount() const` | Current direct child count |
| `GameObject@ getChild(int index) const` | Direct child, or null for an invalid/missing index |
| `bool setParent(GameObject@ parent)` | Reparent; null detaches, cycles are rejected |
| `bool GetComponent(T@ &out component) const` | One overload per native component type; see the directory below |
| `GameObject@ clone() const` | Clone the native subtree and authored settings, not its VM state |
| `void destroy(float delay = 0)` | Queue subtree removal after a playing-time delay |
| `bool call(const string &in callback)` | Invoke a named `void Callback()` on the active, loaded target attachment |

Child indices follow current ECS iteration; they are not persistent IDs.
Destroy is deferred to a safe callback boundary. New clone/prefab attachments load
on the next synchronization. Cross-script calls can suspend; success then means
accepted execution, not completion of the continuation. See [scene lifetime rules](gameplay-scripting.md#scene-and-hierarchy).

## Input namespace

| Declaration | Behavior |
| --- | --- |
| `bool Input::isButtonDown(const string &in name)` | Named digital action held |
| `bool Input::isButtonPressed(const string &in name)` | Press edge |
| `bool Input::isButtonReleased(const string &in name)` | Release edge |
| `bool Input::setMouseLocked(bool locked)` | Request native capture/release; return success |

Action names are limited to 128 bytes. Missing actions or disabled gameplay input
return false. FixedUpdate uses fixed-step input edges. Capture requires focused
gameplay input. Raw keyboard/mouse axes and named analog-axis APIs are not exposed;
native FPSCamera/TPSCamera retain their own input behavior.

## Components

**33 types. One dropdown per component.** Each section lists a lookup example,
property types, access permissions, bounds and native commands. Everything below
is generated from the reviewed component manifest and binding declarations.

- Lookup returns `true` and assigns an existing handle, or `false` and assigns null,
  replacing the previous handle. It never constructs or adds components.
- Every component exposes `bool isValid() const` and `GameObject@ getOwner() const`.
  Retained handles re-resolve native storage on each operation. Check null and validity.
- Removing a component invalidates its handle while absent. Re-adding that type to
  the same live owner resolves the replacement; destroyed/reused owners never revive it.
- Writes validate numeric bounds, finite vectors, project-relative paths and native
  cross-field constraints. Invalid operations raise an exception rather than exposing
  raw ECS, physics or GPU memory. Vector properties require whole-value reassignment.
- Native commands may queue work. Queue limits, subsystem initialization and asset
  diagnostics still apply. Animation fades are crossfades, not additive layers;
  Stop uses native stop/rewind. Animator setters enforce declared parameter types.
- Runtime component edits follow Play/Stop rollback. Light edits invalidate affected
  bake data; mesh color/specular edits set instance overrides, cleared on material assignment.

Select a component name to jump to it, then expand its dropdown. The same generated
catalog is available [on its own page](components-scripting.md).

<!-- COMPONENTS:START -->

<div class="api-component-index" aria-label="Component index">
<a href="#transform">Transform</a>
<a href="#charactercontroller">CharacterController</a>
<a href="#rigidbody">RigidBody</a>
<a href="#collider">Collider</a>
<a href="#camera">Camera</a>
<a href="#fpscamera">FPSCamera</a>
<a href="#tpscamera">TPSCamera</a>
<a href="#audiosource">AudioSource</a>
<a href="#audiolistener">AudioListener</a>
<a href="#animation">Animation</a>
<a href="#animator">Animator</a>
<a href="#boneattachment">BoneAttachment</a>
<a href="#meshrenderer">MeshRenderer</a>
<a href="#directionallight">DirectionalLight</a>
<a href="#pointlight">PointLight</a>
<a href="#spotlight">SpotLight</a>
<a href="#skybox">Skybox</a>
<a href="#fog">Fog</a>
<a href="#cloudsystem">CloudSystem</a>
<a href="#river">River</a>
<a href="#water">Water</a>
<a href="#terrain">Terrain</a>
<a href="#navmeshagent">NavMeshAgent</a>
<a href="#navmeshobstacle">NavMeshObstacle</a>
<a href="#laser">Laser</a>
<a href="#decal">Decal</a>
<a href="#lightshafts">LightShafts</a>
<a href="#recoil">Recoil</a>
<a href="#particlesystem">ParticleSystem</a>
<a href="#raycast">Raycast</a>
<a href="#vehicle">Vehicle</a>
<a href="#angelscript">AngelScript</a>
<a href="#cameraeffects">CameraEffects</a>
</div>

<details class="api-component" id="transform" markdown="1">
<summary><span>Transform</span><span class="api-count">3 properties · 9 commands</span></summary>

#### Access Transform

```angelscript
Transform@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool isStatic` | Read / write | false / true |
| `Vector3 position` | Read / write | -1000000 … 1000000 |
| `Vector3 scale` | Read / write | -1000000 … 1000000 |

#### Commands and accessors

- `Vector3 forward() const`
- `Vector3 right() const`
- `Vector3 up() const`
- `void setEulerAngles(const Vector3 &in degrees)`
- `Vector3 backward() const`
- `Vector3 left() const`
- `Vector3 down() const`
- `Quaternion get_rotation() const property`
- `void set_rotation(const Quaternion &in rotation) property`

</details>

<details class="api-component" id="charactercontroller" markdown="1">
<summary><span>CharacterController</span><span class="api-count">11 properties · 4 commands</span></summary>

#### Access CharacterController

```angelscript
CharacterController@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool canMove` | Read / write | false / true |
| `bool canJump` | Read / write | false / true |
| `bool canSprint` | Read / write | false / true |
| `bool isGrounded` | Read only | native runtime value |
| `bool isJumping` | Read only | native runtime value |
| `bool isMoving` | Read only | native runtime value |
| `bool isSprinting` | Read only | native runtime value |
| `float speed` | Read / write | 0 … 100 |
| `float sprintMultiplier` | Read / write | 1 … 10 |
| `float jumpSpeed` | Read / write | 0 … 100 |
| `float groundProbe` | Read / write | 0.001 … 10 |

#### Commands and accessors

- `void move(const Vector3 &in direction, bool sprint = false)`
- `void jump()`
- `void stop()`
- `void sprint(bool enabled = true)`

</details>

<details class="api-component" id="rigidbody" markdown="1">
<summary><span>RigidBody</span><span class="api-count">8 properties · 9 commands</span></summary>

#### Access RigidBody

```angelscript
RigidBody@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool useGravity` | Read / write | false / true |
| `bool isKinematic` | Read / write | false / true |
| `bool floatOnRivers` | Read / write | false / true |
| `float mass` | Read / write | 0 … 1000000 |
| `float drag` | Read / write | 0 … 100 |
| `float angularDrag` | Read / write | 0 … 100 |
| `Vector3 linearVelocity` | Read / write | -1000000 … 1000000 |
| `Vector3 angularVelocity` | Read / write | -1000000 … 1000000 |

#### Commands and accessors

- `void addForce(const Vector3 &in value)`
- `void addImpulse(const Vector3 &in value)`
- `Vector3 getVelocity() const`
- `void setVelocity(const Vector3 &in value)`
- `void addVelocity(const Vector3 &in value)`
- `void stop()`
- `void movePosition(const Vector3 &in position)`
- `void moveRotation(const Vector3 &in degrees)`
- `void moveRotation(const Quaternion &in rotation)`

</details>

<details class="api-component" id="collider" markdown="1">
<summary><span>Collider</span><span class="api-count">9 properties · 2 commands</span></summary>

#### Access Collider

```angelscript
Collider@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool isTrigger` | Read / write | false / true |
| `float friction` | Read / write | 0 … 10 |
| `float bounciness` | Read / write | 0 … 1 |
| `float radius` | Read / write | 0.001 … 10000 |
| `float height` | Read / write | 0 … 10000 |
| `Vector3 size` | Read / write | 0.001 … 100000 |
| `Vector3 center` | Read / write | -1000000 … 1000000 |
| `string model` | Read / write | project-relative asset path |
| `int meshDetail` | Read / write | 2 … 15 |

#### Commands and accessors

- `int get_shape() const property`
- `void set_shape(int value) property`

</details>

<details class="api-component" id="camera" markdown="1">
<summary><span>Camera</span><span class="api-count">15 properties · 13 commands</span></summary>

#### Access Camera

```angelscript
Camera@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool active` | Read / write | false / true |
| `bool orthographic` | Read / write | false / true |
| `bool tracking` | Read / write | false / true |
| `bool following` | Read / write | false / true |
| `float fieldOfView` | Read / write | 1 … 179 |
| `float nearClip` | Read / write | 0.001 … 10000 |
| `float farClip` | Read / write | 0.002 … 1000000 |
| `float orthographicSize` | Read / write | 0.001 … 100000 |
| `float viewportX` | Read / write | 0 … 1 |
| `float viewportY` | Read / write | 0 … 1 |
| `float viewportWidth` | Read / write | 0.001 … 1 |
| `float viewportHeight` | Read / write | 0.001 … 1 |
| `float aspect` | Read only | native runtime value |
| `Vector3 target` | Read / write | -1000000 … 1000000 |
| `Vector3 followOffset` | Read / write | -1000000 … 1000000 |

#### Commands and accessors

- `GameObject@ getTarget() const`
- `void setTarget(GameObject@ object)`
- `void setActive()`
- `void setShake(float intensity, float seconds)`
- `void setViewport(float x, float y, float width, float height)`
- `Vector3 worldToScreen(const Vector3 &in point) const`
- `Vector3 screenToWorld(const Vector3 &in point) const`
- `void lookAt(GameObject@ target)`
- `void lookAt(const Vector3 &in target)`
- `void trackTarget(GameObject@ target)`
- `void trackTarget(const Vector3 &in target)`
- `void setFollowTarget(GameObject@ target, const Vector3 &in offset)`
- `void setFollowTarget(const Vector3 &in target, const Vector3 &in offset)`

</details>

<details class="api-component" id="fpscamera" markdown="1">
<summary><span>FPSCamera</span><span class="api-count">4 properties · 3 commands</span></summary>

#### Access FPSCamera

```angelscript
FPSCamera@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool isFreecam` | Read / write | false / true |
| `bool mouseLook` | Read / write | false / true |
| `float sensitivity` | Read / write | 0.001 … 10 |
| `float speed` | Read / write | 0 … 1000 |

#### Commands and accessors

- `void setIsFreecam(bool value)`
- `bool getIsFreecam() const`
- `void linkToCharacter(CharacterController@ controller, const Vector3 &in offset)`

</details>

<details class="api-component" id="tpscamera" markdown="1">
<summary><span>TPSCamera</span><span class="api-count">17 properties · 2 commands</span></summary>

#### Access TPSCamera

```angelscript
TPSCamera@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool mouseLook` | Read / write | false / true |
| `bool collision` | Read / write | false / true |
| `bool lockMouse` | Read / write | false / true |
| `float distance` | Read / write | 0.1 … 1000 |
| `float minDistance` | Read / write | 0.1 … 1000 |
| `float maxDistance` | Read / write | 0.1 … 1000 |
| `float yaw` | Read / write | -1000000 … 1000000 |
| `float pitch` | Read / write | -89 … 89 |
| `float minPitch` | Read / write | -89 … 89 |
| `float maxPitch` | Read / write | -89 … 89 |
| `float sensitivity` | Read / write | 0.001 … 10 |
| `float zoomSpeed` | Read / write | 0 … 100 |
| `float smoothing` | Read / write | 0 … 100 |
| `float shoulder` | Read / write | -100 … 100 |
| `float collisionRadius` | Read / write | 0.01 … 10 |
| `Vector3 offset` | Read / write | -1000000 … 1000000 |

#### Commands and accessors

- `GameObject@ getTarget() const`
- `void setTarget(GameObject@ object)`

</details>

<details class="api-component" id="audiosource" markdown="1">
<summary><span>AudioSource</span><span class="api-count">9 properties · 17 commands</span></summary>

#### Access AudioSource

```angelscript
AudioSource@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool looping` | Read / write | false / true |
| `bool muted` | Read / write | false / true |
| `bool playOnStart` | Read / write | false / true |
| `float volume` | Read / write | 0 … 1 |
| `float pitch` | Read / write | 0.1 … 4 |
| `float pan` | Read / write | -1 … 1 |
| `float distance` | Read / write | 0 … 10000 |
| `float blend` | Read / write | 0 … 1 |
| `string clip` | Read / write | project-relative asset path |

#### Commands and accessors

- `void play()`
- `void stop()`
- `void pause()`
- `void resume()`
- `bool isPlaying() const`
- `void playOneShot(const string &in path)`
- `void fadeIn(float seconds)`
- `void fadeOut(float seconds)`
- `float setVolume(float value)`
- `float setPitch(float value)`
- `float setPan(float value)`
- `float setDistance(float value)`
- `float setSpatialBlend(float value)`
- `float spatialBlend(float value)`
- `bool setLooping(bool value)`
- `void mute()`
- `void unmute()`

</details>

<details class="api-component" id="audiolistener" markdown="1">
<summary><span>AudioListener</span><span class="api-count">1 properties · 2 commands</span></summary>

#### Access AudioListener

```angelscript
AudioListener@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |

#### Commands and accessors

- `void pause()`
- `void start()`

</details>

<details class="api-component" id="animation" markdown="1">
<summary><span>Animation</span><span class="api-count">9 properties · 6 commands</span></summary>

#### Access Animation

```angelscript
Animation@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool loop` | Read / write | false / true |
| `bool playOnStart` | Read / write | false / true |
| `bool isPlaying` | Read only | native runtime value |
| `bool paused` | Read only | native runtime value |
| `float time` | Read only | native runtime value |
| `float duration` | Read only | native runtime value |
| `string clip` | Read / write | project-relative asset path |
| `string model` | Read only | native runtime value |
| `string error` | Read only | native runtime value |

#### Commands and accessors

- `void play()`
- `void stop()`
- `void pause()`
- `void resume()`
- `void crossFade(const string &in clip, float seconds)`
- `void reset()`

</details>

<details class="api-component" id="animator" markdown="1">
<summary><span>Animator</span><span class="api-count">9 properties · 8 commands</span></summary>

#### Access Animator

```angelscript
Animator@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool playOnStart` | Read / write | false / true |
| `bool playing` | Read only | native runtime value |
| `bool paused` | Read only | native runtime value |
| `float stateTime` | Read only | native runtime value |
| `float transitionRemaining` | Read only | native runtime value |
| `string controller` | Read / write | project-relative asset path |
| `string state` | Read only | native runtime value |
| `string error` | Read only | native runtime value |

#### Commands and accessors

- `void play(const string &in state)`
- `void crossFade(const string &in state, float seconds)`
- `void stop()`
- `void pause()`
- `void resume()`
- `void setBool(const string &in name, bool value)`
- `void setInt(const string &in name, int value)`
- `void setFloat(const string &in name, float value)`

</details>

<details class="api-component" id="boneattachment" markdown="1">
<summary><span>BoneAttachment</span><span class="api-count">5 properties · 2 commands</span></summary>

#### Access BoneAttachment

```angelscript
BoneAttachment@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `Vector3 offset` | Read / write | -1000000 … 1000000 |
| `Vector3 rotation` | Read / write | -1000000 … 1000000 |
| `string error` | Read only | native runtime value |
| `int node` | Read / write | -1 … 4095 |

#### Commands and accessors

- `GameObject@ getSource() const`
- `void setSource(GameObject@ object)`

</details>

<details class="api-component" id="meshrenderer" markdown="1">
<summary><span>MeshRenderer</span><span class="api-count">6 properties · 10 commands</span></summary>

#### Access MeshRenderer

```angelscript
MeshRenderer@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool castShadow` | Read / write | false / true |
| `bool checkerboard` | Read / write | false / true |
| `float specular` | Read / write | 0 … 1 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string material` | Read / write | project-relative asset path |
| `string model` | Read / write | project-relative asset path |

#### Commands and accessors

- `void setMaterial(const string &in path)`
- `void resetMaterialOverrides()`
- `void setMaterialColor(const Vector3 &in color)`
- `void setMaterialTexture(const string &in path)`
- `void setMaterialNormalMap(const string &in path)`
- `void setMaterialShader(const string &in name)`
- `void setMaterialNormalStrength(float value)`
- `void setMaterialTiling(float x, float y)`
- `void setMaterialAlpha(float value)`
- `void setMaterialSpecular(float value)`

</details>

<details class="api-component" id="directionallight" markdown="1">
<summary><span>DirectionalLight</span><span class="api-count">12 properties · 0 commands</span></summary>

#### Access DirectionalLight

```angelscript
DirectionalLight@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool shadows` | Read / write | false / true |
| `float softness` | Read / write | 0 … 10 |
| `float intensity` | Read / write | 0 … 1000 |
| `float range` | Read / write | 0.1 … 10000 |
| `float innerAngle` | Read / write | 0 … 84.99 |
| `float outerAngle` | Read / write | 0.001 … 85 |
| `float shadowDistance` | Read / write | 1 … 1000 |
| `float shadowBias` | Read / write | 0 … 0.05 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string cookie` | Read / write | project-relative asset path |
| `int shadowQuality` | Read / write | 0 … 3 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="pointlight" markdown="1">
<summary><span>PointLight</span><span class="api-count">12 properties · 0 commands</span></summary>

#### Access PointLight

```angelscript
PointLight@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool shadows` | Read / write | false / true |
| `float softness` | Read / write | 0 … 10 |
| `float intensity` | Read / write | 0 … 1000 |
| `float range` | Read / write | 0.1 … 10000 |
| `float innerAngle` | Read / write | 0 … 84.99 |
| `float outerAngle` | Read / write | 0.001 … 85 |
| `float shadowDistance` | Read / write | 1 … 1000 |
| `float shadowBias` | Read / write | 0 … 0.05 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string cookie` | Read / write | project-relative asset path |
| `int shadowQuality` | Read / write | 0 … 3 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="spotlight" markdown="1">
<summary><span>SpotLight</span><span class="api-count">12 properties · 0 commands</span></summary>

#### Access SpotLight

```angelscript
SpotLight@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool shadows` | Read / write | false / true |
| `float softness` | Read / write | 0 … 10 |
| `float intensity` | Read / write | 0 … 1000 |
| `float range` | Read / write | 0.1 … 10000 |
| `float innerAngle` | Read / write | 0 … 84.99 |
| `float outerAngle` | Read / write | 0.001 … 85 |
| `float shadowDistance` | Read / write | 1 … 1000 |
| `float shadowBias` | Read / write | 0 … 0.05 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string cookie` | Read / write | project-relative asset path |
| `int shadowQuality` | Read / write | 0 … 3 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="skybox" markdown="1">
<summary><span>Skybox</span><span class="api-count">14 properties · 5 commands</span></summary>

#### Access Skybox

```angelscript
Skybox@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool affectEnvironment` | Read / write | false / true |
| `bool hdrCompression` | Read / write | false / true |
| `float environmentIntensity` | Read / write | 0 … 5 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string right` | Read / write | project-relative asset path |
| `string left` | Read / write | project-relative asset path |
| `string top` | Read / write | project-relative asset path |
| `string bottom` | Read / write | project-relative asset path |
| `string front` | Read / write | project-relative asset path |
| `string back` | Read / write | project-relative asset path |
| `string hdr` | Read / write | project-relative asset path |
| `string cubemap` | Read / write | project-relative asset path |
| `int type` | Read / write | 0 … 1 |

#### Commands and accessors

- `void setType(const string &in type)`
- `void setHDR(const string &in path)`
- `void setCubemap(const string &in path)`
- `void setFace(const string &in face, const string &in path)`
- `void fadeTo(Skybox@ destination, float speed)`

</details>

<details class="api-component" id="fog" markdown="1">
<summary><span>Fog</span><span class="api-count">5 properties · 0 commands</span></summary>

#### Access Fog

```angelscript
Fog@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `float density` | Read / write | 0 … 10 |
| `float start` | Read / write | 0 … 999999 |
| `float end` | Read / write | 0.001 … 1000000 |
| `Vector3 color` | Read / write | 0 … 1 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="cloudsystem" markdown="1">
<summary><span>CloudSystem</span><span class="api-count">10 properties · 0 commands</span></summary>

#### Access CloudSystem

```angelscript
CloudSystem@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool volumetric` | Read / write | false / true |
| `float coverage` | Read / write | 0 … 1 |
| `float density` | Read / write | 0 … 5 |
| `float scale` | Read / write | 0.001 … 10 |
| `float speed` | Read / write | -100 … 100 |
| `float opacity` | Read / write | 0 … 1 |
| `Vector3 color` | Read / write | 0 … 1 |
| `Vector3 size` | Read / write | 0.1 … 10000 |
| `int steps` | Read / write | 4 … 24 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="river" markdown="1">
<summary><span>River</span><span class="api-count">18 properties · 3 commands</span></summary>

#### Access River

```angelscript
River@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool flowing` | Read / write | false / true |
| `bool transparent` | Read / write | false / true |
| `bool collisionEffects` | Read / write | false / true |
| `float flowAmount` | Read / write | 0 … 2 |
| `float collisionStrength` | Read / write | 0 … 2 |
| `float width` | Read / write | 0.05 … 1000 |
| `float opacity` | Read / write | 0 … 1 |
| `float speed` | Read / write | -100 … 100 |
| `float waveScale` | Read / write | 0.01 … 100 |
| `float waveStrength` | Read / write | 0 … 1 |
| `float foam` | Read / write | 0 … 1 |
| `float waveHeight` | Read / write | 0 … 3 |
| `float waveLength` | Read / write | 0.1 … 100 |
| `float waveSpeed` | Read / write | 0 … 10 |
| `Vector3 color` | Read / write | 0 … 1 |
| `int subdivisions` | Read / write | 2 … 32 |
| `int shaderStyle` | Read / write | 0 … 7 |

#### Commands and accessors

- `int pointCount() const`
- `Vector3 getPoint(int index) const`
- `void setPoint(int index, const Vector3 &in point)`

</details>

<details class="api-component" id="water" markdown="1">
<summary><span>Water</span><span class="api-count">19 properties · 0 commands</span></summary>

#### Access Water

```angelscript
Water@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool flowing` | Read / write | false / true |
| `bool transparent` | Read / write | false / true |
| `bool collisionEffects` | Read / write | false / true |
| `float flowAmount` | Read / write | 0 … 2 |
| `float collisionStrength` | Read / write | 0 … 2 |
| `float width` | Read / write | 0.05 … 1000 |
| `float opacity` | Read / write | 0 … 1 |
| `float speed` | Read / write | -100 … 100 |
| `float waveScale` | Read / write | 0.01 … 100 |
| `float waveStrength` | Read / write | 0 … 1 |
| `float foam` | Read / write | 0 … 1 |
| `float waveHeight` | Read / write | 0 … 3 |
| `float waveLength` | Read / write | 0.1 … 100 |
| `float waveSpeed` | Read / write | 0 … 10 |
| `Vector3 color` | Read / write | 0 … 1 |
| `string mesh` | Read / write | project-relative asset path |
| `int subdivisions` | Read / write | 2 … 32 |
| `int shaderStyle` | Read / write | 0 … 7 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="terrain" markdown="1">
<summary><span>Terrain</span><span class="api-count">1 properties · 3 commands</span></summary>

#### Access Terrain

```angelscript
Terrain@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `string asset` | Read only | native runtime value |

#### Commands and accessors

- `int get_resolution() const property`
- `float get_size() const property`
- `float getHeight(int x, int z) const`

</details>

<details class="api-component" id="navmeshagent" markdown="1">
<summary><span>NavMeshAgent</span><span class="api-count">12 properties · 7 commands</span></summary>

#### Access NavMeshAgent

```angelscript
NavMeshAgent@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool stopped` | Read / write | false / true |
| `bool updateRotation` | Read / write | false / true |
| `bool hasPath` | Read only | native runtime value |
| `bool pathPending` | Read only | native runtime value |
| `float speed` | Read / write | 0 … 100 |
| `float stoppingDistance` | Read / write | 0.01 … 10 |
| `float heightOffset` | Read / write | -1000 … 1000 |
| `float angularSpeed` | Read / write | 0 … 3600 |
| `float remainingDistance` | Read only | native runtime value |
| `Vector3 velocity` | Read only | native runtime value |
| `string status` | Read only | native runtime value |

#### Commands and accessors

- `void setDestination(const Vector3 &in destination)`
- `void resetPath()`
- `void stop()`
- `void start()`
- `void setSpeed(float speed)`
- `void setHeightOffset(float height)`
- `float get_distance() const property`

</details>

<details class="api-component" id="navmeshobstacle" markdown="1">
<summary><span>NavMeshObstacle</span><span class="api-count">3 properties · 0 commands</span></summary>

#### Access NavMeshObstacle

```angelscript
NavMeshObstacle@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `Vector3 size` | Read / write | 0.01 … 10000 |
| `Vector3 center` | Read / write | -100000 … 100000 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="laser" markdown="1">
<summary><span>Laser</span><span class="api-count">11 properties · 0 commands</span></summary>

#### Access Laser

```angelscript
Laser@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool hit` | Read only | native runtime value |
| `bool ready` | Read only | native runtime value |
| `float intensity` | Read / write | 0 … 100 |
| `float range` | Read / write | 0.01 … 100000 |
| `float width` | Read / write | 0.001 … 100 |
| `float glowWidth` | Read / write | 0.001 … 100 |
| `float impactSize` | Read / write | 0 … 100 |
| `Vector3 color` | Read / write | 0 … 100 |
| `Vector3 end` | Read only | native runtime value |
| `Vector3 hitNormal` | Read only | native runtime value |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="decal" markdown="1">
<summary><span>Decal</span><span class="api-count">9 properties · 0 commands</span></summary>

#### Access Decal

```angelscript
Decal@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `float opacity` | Read / write | 0 … 1 |
| `float width` | Read / write | 0.001 … 1000 |
| `float height` | Read / write | 0.001 … 1000 |
| `float depth` | Read / write | 0.001 … 1000 |
| `Vector3 color` | Read / write | 0 … 16 |
| `string texture` | Read / write | project-relative asset path |
| `int sortingOrder` | Read / write | -10000 … 10000 |
| `uint layerMask` | Read / write | 0 … 4294967295 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="lightshafts" markdown="1">
<summary><span>LightShafts</span><span class="api-count">14 properties · 0 commands</span></summary>

#### Access LightShafts

```angelscript
LightShafts@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool useBakedTexture` | Read / write | false / true |
| `float height` | Read / write | 0.01 … 10000 |
| `float width` | Read / write | 0.001 … 1000 |
| `float endWidth` | Read / write | 0.001 … 1000 |
| `float intensity` | Read / write | 0 … 100 |
| `float density` | Read / write | 0 … 10 |
| `float falloff` | Read / write | 0.01 … 100 |
| `float streaks` | Read / write | 0 … 1000 |
| `float fade` | Read / write | 0 … 1 |
| `float nearFade` | Read / write | 0 … 1000 |
| `Vector3 direction` | Read / write | -1000000 … 1000000 |
| `Vector3 color` | Read / write | 0 … 100 |
| `string texture` | Read / write | project-relative asset path |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="recoil" markdown="1">
<summary><span>Recoil</span><span class="api-count">25 properties · 7 commands</span></summary>

#### Access Recoil

```angelscript
Recoil@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool playOnStart` | Read / write | false / true |
| `bool sequenceLoop` | Read / write | false / true |
| `bool firing` | Read only | native runtime value |
| `float pitch` | Read / write | -45 … 45 |
| `float yaw` | Read / write | -45 … 45 |
| `float roll` | Read / write | -45 … 45 |
| `float back` | Read / write | -1 … 1 |
| `float up` | Read / write | -1 … 1 |
| `float side` | Read / write | -1 … 1 |
| `float rotationRandom` | Read / write | 0 … 45 |
| `float positionRandom` | Read / write | 0 … 2 |
| `float frequency` | Read / write | 0.1 … 40 |
| `float damping` | Read / write | 0.1 … 3 |
| `float positionFrequency` | Read / write | 0.1 … 40 |
| `float positionDamping` | Read / write | 0.1 … 3 |
| `float maxAngle` | Read / write | 0 … 89 |
| `float maxDistance` | Read / write | 0 … 2 |
| `float interval` | Read / write | 0.01 … 60 |
| `float duration` | Read / write | 0 … 3600 |
| `float delay` | Read / write | 0 … 3600 |
| `float strength` | Read / write | 0 … 10 |
| `float recovery` | Read / write | 0.1 … 4 |
| `int burstCount` | Read / write | 0 … 100000 |
| `int seed` | Read / write | 0 … 2147483647 |

#### Commands and accessors

- `void trigger(float strength = 1)`
- `void start()`
- `void startSequence()`
- `void stop()`
- `void reset()`
- `void playSequence()`
- `void setSequence(const array<float> &in times, const array<float> &in strengths)`

</details>

<details class="api-component" id="particlesystem" markdown="1">
<summary><span>ParticleSystem</span><span class="api-count">44 properties · 7 commands</span></summary>

#### Access ParticleSystem

```angelscript
ParticleSystem@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool loop` | Read / write | false / true |
| `bool playOnAwake` | Read / write | false / true |
| `bool localSpace` | Read / write | false / true |
| `bool collision` | Read / write | false / true |
| `bool useSpriteSheet` | Read / write | false / true |
| `bool playing` | Read only | native runtime value |
| `bool paused` | Read only | native runtime value |
| `bool emitting` | Read only | native runtime value |
| `float restitution` | Read / write | 0 … 1 |
| `float collisionFriction` | Read / write | 0 … 1 |
| `float duration` | Read / write | 0.01 … 3600 |
| `float startDelay` | Read / write | 0 … 3600 |
| `float rate` | Read / write | 0 … 10000 |
| `float lifetimeMin` | Read / write | 0.01 … 120 |
| `float lifetimeMax` | Read / write | 0.01 … 120 |
| `float speedMin` | Read / write | 0 … 1000 |
| `float speedMax` | Read / write | 0 … 1000 |
| `float sizeMin` | Read / write | 0.001 … 1000 |
| `float sizeMax` | Read / write | 0.001 … 1000 |
| `float endSize` | Read / write | 0 … 1000 |
| `float alpha` | Read / write | 0 … 1 |
| `float endAlpha` | Read / write | 0 … 1 |
| `float radius` | Read / write | 0 … 1000 |
| `float coneAngle` | Read / write | 0 … 90 |
| `float drag` | Read / write | 0 … 100 |
| `float rotationMin` | Read / write | -36000 … 36000 |
| `float rotationMax` | Read / write | -36000 … 36000 |
| `float angularVelocity` | Read / write | -36000 … 36000 |
| `float frameRate` | Read / write | 0 … 1000 |
| `Vector3 color` | Read / write | 0 … 16 |
| `Vector3 endColor` | Read / write | 0 … 16 |
| `Vector3 direction` | Read / write | -1000 … 1000 |
| `Vector3 velocity` | Read / write | -1000 … 1000 |
| `Vector3 gravity` | Read / write | -1000 … 1000 |
| `Vector3 boxSize` | Read / write | 0 … 1000 |
| `string texture` | Read / write | project-relative asset path |
| `int maxParticles` | Read / write | 1 … 10000 |
| `int burstCount` | Read / write | 0 … 10000 |
| `int shape` | Read / write | 0 … 3 |
| `int blend` | Read / write | 0 … 1 |
| `int sprite` | Read / write | 0 … 2 |
| `int seed` | Read / write | 0 … 2147483647 |
| `int sheetColumns` | Read / write | 1 … 64 |
| `int sheetRows` | Read / write | 1 … 64 |

#### Commands and accessors

- `void play()`
- `void stop()`
- `void pause()`
- `void resume()`
- `void restart()`
- `void clear()`
- `void emit(int count)`

</details>

<details class="api-component" id="raycast" markdown="1">
<summary><span>Raycast</span><span class="api-count">8 properties · 3 commands</span></summary>

#### Access Raycast

```angelscript
Raycast@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool includeTriggers` | Read / write | false / true |
| `float distance` | Read / write | 0.001 … 1000000 |
| `float radius` | Read / write | 0.001 … 10000 |
| `float angle` | Read / write | 0 … 360 |
| `Vector3 offset` | Read / write | -1000000 … 1000000 |
| `int type` | Read / write | 0 … 2 |
| `int samples` | Read / write | 1 … 1000 |
| `uint layerMask` | Read / write | 0 … 4294967295 |

#### Commands and accessors

- `RayHit@ castNearest() const`
- `array<RayHit@>@ castAll() const`
- `void setLayers(const array<string> &in names)`

</details>

<details class="api-component" id="vehicle" markdown="1">
<summary><span>Vehicle</span><span class="api-count">22 properties · 0 commands</span></summary>

#### Access Vehicle

```angelscript
Vehicle@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool handbrake` | Read / write | false / true |
| `float throttle` | Read / write | -1 … 1 |
| `float steering` | Read / write | -1 … 1 |
| `float brake` | Read / write | 0 … 1 |
| `float speed` | Read only | native runtime value |
| `int groundedWheels` | Read only | native runtime value |
| `float centerOfMassX` | Read / write | -10.0 … 10.0 |
| `float centerOfMassY` | Read / write | -10.0 … 10.0 |
| `float centerOfMassZ` | Read / write | -10.0 … 10.0 |
| `float wheelBase` | Read / write | 0.2 … 20.0 |
| `float trackWidth` | Read / write | 0.2 … 10.0 |
| `float mountHeight` | Read / write | -10.0 … 10.0 |
| `float wheelRadius` | Read / write | 0.05 … 3.0 |
| `float suspensionLength` | Read / write | 0.05 … 3.0 |
| `float springStrength` | Read / write | 100.0 … 500000.0 |
| `float suspensionDamping` | Read / write | 0.0 … 50000.0 |
| `float engineForce` | Read / write | 0.0 … 200000.0 |
| `float brakeForce` | Read / write | 0.0 … 300000.0 |
| `float tireGrip` | Read / write | 0.05 … 5.0 |
| `float maxSteerAngle` | Read / write | 0.0 … 70.0 |
| `float maxSpeed` | Read / write | 1.0 … 150.0 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="angelscript" markdown="1">
<summary><span>AngelScript</span><span class="api-count">2 properties · 0 commands</span></summary>

#### Access AngelScript

```angelscript
AngelScript@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `string path` | Read only | native runtime value |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<details class="api-component" id="cameraeffects" markdown="1">
<summary><span>CameraEffects</span><span class="api-count">31 properties · 0 commands</span></summary>

#### Access CameraEffects

```angelscript
CameraEffects@ component;
if (self.GetComponent(@component))
{
    // Use the existing native component.
}
```

**Shared methods:** `bool isValid() const` · `GameObject@ getOwner() const`

#### Properties

| Declaration | Access | Accepted values |
| --- | --- | --- |
| `bool enabled` | Read / write | false / true |
| `bool bloom` | Read / write | false / true |
| `bool colorGrading` | Read / write | false / true |
| `bool vignette` | Read / write | false / true |
| `bool depthOfField` | Read / write | false / true |
| `bool motionBlur` | Read / write | false / true |
| `bool filmGrain` | Read / write | false / true |
| `bool chromaticAberration` | Read / write | false / true |
| `bool antiAliasing` | Read / write | false / true |
| `bool ambientOcclusion` | Read / write | false / true |
| `bool nightVision` | Read / write | false / true |
| `bool nausea` | Read / write | false / true |
| `float bloomIntensity` | Read / write | 0.0 … 4.0 |
| `float bloomThreshold` | Read / write | 0.0 … 8.0 |
| `float exposure` | Read / write | -5.0 … 5.0 |
| `float contrast` | Read / write | 0.0 … 2.0 |
| `float saturation` | Read / write | 0.0 … 2.0 |
| `float temperature` | Read / write | -1.0 … 1.0 |
| `float vignetteIntensity` | Read / write | 0.0 … 1.0 |
| `float focusDistance` | Read / write | 0.01 … 10000.0 |
| `float focusRange` | Read / write | 0.01 … 10000.0 |
| `float dofStrength` | Read / write | 0.0 … 1.0 |
| `float motionStrength` | Read / write | 0.0 … 1.0 |
| `float grainIntensity` | Read / write | 0.0 … 0.2 |
| `float aberrationStrength` | Read / write | 0.0 … 0.02 |
| `float aoIntensity` | Read / write | 0.0 … 2.0 |
| `float aoRadius` | Read / write | 0.01 … 5.0 |
| `float nightVisionMode` | Read / write | 0.0 … 1.0 |
| `float nightVisionIntensity` | Read / write | 0.0 … 1.0 |
| `float nauseaIntensity` | Read / write | 0.0 … 1.0 |
| `float nauseaSpeed` | Read / write | 0.0 … 5.0 |

#### Commands and accessors

No additional commands; use the properties and shared methods above.

</details>

<!-- COMPONENTS:END -->

## Gameplay services

These namespace APIs supplement component handles. Expand a service for its main
entry points; the [gameplay manual](gameplay-scripting.md) explains exact signatures,
ordering, validation and native-backend limitations.

<details class="api-service" markdown="1">
<summary>Scene — create, find and spawn</summary>

- `GameObject@ Scene::create(const string &in name)` — create a Transform + name.
- `GameObject@ Scene::find(const string &in name)` — first exact match, or null.
- `GameObject@ Scene::spawnPrefab(const string &in path, const Vector3 &in position, const Vector3 &in euler)` — project-relative prefab; Euler degrees.

Use `object.clone()`, `object.setParent(parent)` and `object.destroy(delay)` for
subtree operations. Destruction is deferred; factories do not recursively Awake
new attachments. See [scene operations](gameplay-scripting.md#scene-and-hierarchy).

</details>

<details class="api-service" markdown="1">
<summary>Physics — queries and RayHit results</summary>

- `Physics::raycast` / `Physics::sphereCast` — return bool and assign `RayHit@ &out hit`.
- `Physics::raycastAll` / `Physics::overlapSphere` — return `array<RayHit@>@`.
- `bool Physics::checkBox(const Vector3 &in center, const Vector3 &in size)` — axis-aligned overlap; size is full edge lengths.

Single-hit calls assign null on a miss. Ray/sphere queries accept layer masks,
trigger inclusion and an ignored owner; `checkBox` uses native unfiltered behavior.
Directions are normalized. Results reflect the last published solver state.

`RayHit` exposes read-only `Vector3 point`, `Vector3 normal`, `float distance` and
`GameObject@ getObject() const`. Entity expiration makes getObject return null.
See [complete query signatures](gameplay-scripting.md#physics-queries).

</details>

<details class="api-service" markdown="1">
<summary>Tasks &amp; Events — waits, delayed calls and subscriptions</summary>

| Declaration | Purpose |
| --- | --- |
| `void Tasks::wait(float seconds)` | Suspend only this callback; zero resumes on a later Update |
| `uint Tasks::after(float seconds, const string &in callback)` | Schedule a named `void Callback()` in this attachment |
| `bool Tasks::cancel(uint id)` | Cancel the caller's pending delayed task |
| `uint Events::subscribe(const string &in event, const string &in callback)` | Subscribe a named, payload-free listener |
| `void Events::unsubscribe(uint id)` | Remove the caller's subscription |
| `void Events::emit(const string &in event)` | Queue a scene-local named event |

```angelscript
void Start()
{
    Tasks::wait(0.5f);
    Tasks::after(1.0f, "Finish");
}
void Finish() { print("Finished"); }
```

Waits preserve the stack without blocking other callbacks. Tasks freeze with
inactive owners and clean up on removal/Stop. Avoid starting a fresh waiting Update
every frame. Listener-emitted events defer to a later Update to avoid recursion.
See [task and event rules](gameplay-scripting.md#tasks-waits-and-named-events).

</details>

<details class="api-service" markdown="1">
<summary>Levels — deferred world transitions</summary>

- `string Levels::current()`
- `bool Levels::busy()`
- `bool Levels::load(const string &in name)`
- `bool Levels::next()` / `bool Levels::previous()`

Requests report acceptance, not completion. The native host stages/preloads and
publishes a new world outside script execution. New scenes get fresh modules.
Unknown levels, busy transitions and sequence boundaries return false.

</details>

<details class="api-service" markdown="1">
<summary>SaveData — persistent game-owned records</summary>

- `void SaveData::set(const string &in key, const string &in value)`
- `string SaveData::get(const string &in key, const string &in fallback = "")`
- `bool SaveData::has(const string &in key)`
- `void SaveData::remove(const string &in key)`

String records persist immediately in a game-namespaced user-data directory,
separate from assets and level files. Scripts cannot choose filesystem paths.
**Play rollback does not roll back saves.** See [storage identity, errors and limits](gameplay-scripting.md#save-data).

</details>

## Inspector fields

Non-const, unnamespaced global `bool`, `int`, `float`, `string` and `Vector3`
variables support explicit authored overrides. Choose **Inspect script fields →
Override name**, edit the typed value, or choose **Use source default** to remove it.

Discovery compiles declarations without running project initializers in the editor.
New overrides start at zero/false/empty, not the source initializer. Values apply
after source initialization and self assignment, **before Awake**; editing Inspector
does not live-update an already-running global. Handles, classes, consts and injected
self are excluded. Removed or renamed fields are ignored; type changes produce a
diagnostic. Overrides persist in level/prefab settings and editor undo, not VM state.

See [field lifecycle details](gameplay-scripting.md#cross-script-calls-and-inspector-fields).
Retired Lua fields are discarded, not converted into AngelScript overrides.

## Limits and errors

| Resource | Bound / behavior |
| --- | --- |
| Source | Project-relative `.as`, up to 64 KiB per attachment |
| Attachments | Up to 256 live modules |
| Execution | 10 ms / 100,000 line-callback budget per callback, initializer or resume |
| Callback dispatch | Up to 512 executions per script tick; eight nested cross-script calls |
| Scene mutation | 128 scene commands per script tick; 256 destruction timers; 10,000 objects |
| Tasks / waits | 128 delayed tasks; 128 suspended contexts; delays up to one day |
| Events | 256 subscriptions; 64 queued events; 128-byte event/callback names |
| Physics results | Up to 1024 hits per query result array |
| Notifications | 4096 contact deliveries; up to 32 playback occurrences per kind per sample |
| Field overrides | Up to 128 typed overrides per attachment |
| Save records | 1024 keys; 128-byte nonempty keys; 4096-byte values; 1 MiB file |

Compile diagnostics identify asset, row and column. Exceptions and watchdog aborts
stop the affected attachment and reset its controller requests. Diagnostic messages
are bounded. Native operations, compilation and teardown are not fully preemptible:
these limits are **not** a total frame-time guarantee or a hard script-heap quota.

SDK strings support literals, assignment, concatenation and standard string
operations; use `print("x=" + self.position.x)`, not arbitrary object print overloads.
The SDK array add-on is available for query results and language-level arrays.

> **Trusted project code only.** No arbitrary filesystem/process API, native module
> loader, include/package resolver or runtime eval is exposed. Gameplay UI and
> pre-quit hooks remain absent. The integrated editor is native authoring UI only. This reference documents
> reviewed native gameplay bindings—not every language feature or internal member.

## Continue learning

- [Language lessons](learn-angelscript.md) — syntax, handles and practical examples.
- [Script integration](scripting.md) — attaching, activation, serialization and exports.
- [Gameplay services](gameplay-scripting.md) — full service semantics and limits.
- [FPS setup](first-person.md) — collision-aware movement and native camera look.
- [Manual verification](../docs/manual/component-scripting.md) — performed checks and remaining platform verification.
