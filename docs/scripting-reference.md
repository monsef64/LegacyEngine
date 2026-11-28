# AngelScript API reference

This is the complete initial **bound engine API**, not every AngelScript language
feature. See the [guide](scripting.md) for attachment, lifecycle, budgets and exports.
Only the declarations documented here are engine bindings. Earlier hypothetical
class-based component examples are not implemented. Learn the language in
[Learn AngelScript](learn-angelscript.md).

## Globals

| Declaration | Meaning |
| --- | --- |
| `GameObject@ self` | Engine-supplied owner handle, assigned before Awake |
| `void print(const string &in text)` | Write a bounded message to Console / engine log |

## Lifecycle callbacks

All callbacks are optional global functions, return void, and have exactly these
case-sensitive signatures:

| Callback | When it runs |
| --- | --- |
| `void Awake()` | Once on initial module load on an active owner, after self assignment |
| `void Start()` | Once after Awake, when active, before the first Update/FixedUpdate |
| `void Update(float dt)` | Each playing frame; dt is capped simulation seconds |
| `void FixedUpdate(float dt)` | Before a native fixed physics step; fixed-step input edges |
| `void Destroy()` | Runtime stop or attachment removal/replacement, unless failed |

Module loading is deferred while its owner is inactive. Awake may deactivate the
owner: Start then waits for reactivation without a second Awake. Pause/inactivity
freeze callbacks. Disabling and later restarting a script component creates a new
module; Stop/Play resets globals. A failed attachment does not run Destroy.

```angelscript
void Awake() { print("Owner: " + self.getName()); }
void Start() { print("Hello from AngelScript"); }
void Update(float dt) { self.translate(dt, 0.0f, 0.0f); }
```

Awake runs once before Start, after self is assigned. See the guide for activation
and callback ordering. Names are case-sensitive; on-prefixed names are not aliases.

## Vector3

A value type with writable float fields `x`, `y`, `z`.

- `Vector3()` initializes zero.
- `Vector3(float x, float y, float z)` and copy construction.
- `Vector3 opAdd(const Vector3 &in) const`: `a + b`.
- `Vector3 opSub(const Vector3 &in) const`: `a - b`.
- `Vector3 opMul(float) const`: `v * scalar` (not `scalar * v`).
- `float length() const`.
- `Vector3 normalized() const`.

```angelscript
void Update(float dt)
{
    Vector3 direction(1.0f, 0.0f, 1.0f);
    self.position = self.position + direction.normalized() * (5.0f * dt);
}
```

## GameObject

A reference-counted native handle; no script-side constructor. Retaining a handle
never keeps a destroyed scene entity alive. All access checks its generation.

| Declaration | Meaning |
| --- | --- |
| `bool isAlive() const` | Whether the original entity still exists |
| `Vector3 position` | Read/write stored Transform position; getters return a copy |
| `Vector3 scale` | Read/write scale; getters return a copy |
| `void translate(float x, float y, float z)` | Add directly to the stored Transform position |
| `void rotate(float x, float y, float z)` | Apply a local rotation delta in degrees, composed Y-X-Z |
| `string getName() const` | Read object name |
| `void setName(const string &in)` | Set name, at most 1024 bytes, no embedded NUL |
| `void setActive(bool)` | Activate/deactivate the owner; inactive hierarchy pauses callbacks |

The property accessor declarations are `Vector3 get_position() const`,
`void set_position(const Vector3 &in)`, `Vector3 get_scale() const` and
`void set_scale(const Vector3 &in)`, registered as properties. Prefer the property
syntax shown in examples. Read a copy, modify it, and assign it back.

Transform calls require a Transform component and finite coordinates/deltas with
absolute values no larger than 1,000,000. Names permit at most 1024 bytes and no
embedded NUL. Retained handles do not keep destroyed entities alive. Use isAlive
before accessing a handle whose owner may have been removed.

```angelscript
void Start()
{
    self.setName("Scripted object");
    self.scale = Vector3(2.0f, 2.0f, 2.0f);
}
```

## Input namespace

| Declaration | Meaning |
| --- | --- |
| `bool Input::isButtonDown(const string &in name)` | Named action held |
| `bool Input::isButtonPressed(const string &in name)` | Named action press edge |
| `bool Input::isButtonReleased(const string &in name)` | Named action release edge |

Action names are at most 128 bytes. Missing actions or disabled gameplay input
return false. Define bindings in Project > Input Settings.

```angelscript
void Update(float dt)
{
    if (Input::isButtonDown("MoveRight")) self.translate(5.0f * dt, 0.0f, 0.0f);
}
```

## Ownership and activity example

```angelscript
GameObject@ owner;

void Awake() { @owner = self; }

void Update(float dt)
{
    if (owner is null || !owner.isAlive()) return;
    if (Input::isButtonPressed("Rename")) owner.setName("Renamed object");
    if (Input::isButtonPressed("Disable")) owner.setActive(false);
}

void Destroy() { print("Attachment released"); }
```

Define Rename and Disable in Input Settings. Disabling self pauses its own
callbacks; it cannot reactivate itself from an Update that is no longer called.
Use editor/native code or another available native control to reactivate it.

## Strings, execution and errors

SDK standard strings support literals, assignment, concatenation and the SDK's
string operations. This page catalogs engine-owned bindings, not every language
feature or add-on method. There is no print overload promised for arbitrary objects;
pass a string, for example `print("x=" + self.position.x)`.

Source is compiled automatically per attachment from project-relative `.as` assets
(up to 64 KiB). There are at most 256 live attachment modules. Compiler messages
identify asset, row and column. Exceptions/watchdog aborts stop that attachment.
Callback/global-initializer execution uses a 10 ms / 100,000 line-callback budget
and a bounded script call stack; this is not a total frame-time guarantee.
Messages are rate-limited and truncated for diagnostics.

Use trusted project source. There is no hard per-script heap quota, and native
operations/compilation/teardown are not fully preemptible. No runtime eval, filesystem,
process, include/package loader or interactive interpreter is exposed.

## What is not bound

There is no automatic Component base class/owner injection for script classes,
custom Inspector-field reflection, object factory/search, prefab spawning, arbitrary
component lookup, audio/animation/physics command API, level-switching API, UI widget,
save-data, cursor-control, mouse-callback, event-wait or task API. Native editor
features in other guides do not imply additional callable script declarations.

For runnable language lessons, see [Learn AngelScript](learn-angelscript.md).
For saving/export and trusted-code limitations, see [integration](scripting.md).
