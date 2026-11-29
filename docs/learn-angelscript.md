# Learn AngelScript

A practical introduction to the language used by LegacyEngine. These lessons use
only the engine's [current bindings](scripting-reference.md). For attachment,
export and execution rules, see [AngelScript integration](scripting.md).

Each complete example is a **separate `.as` script**, not one file to concatenate.
The examples run on a GameObject with a Transform unless stated otherwise.

## 1. Your first script

Create **Assets > Create > AngelScript (.as)**. Edit the file externally, select
an object, choose **Add Component > AngelScript**, and select the asset. Press Play.

```angelscript
void Awake()
{
    print("Hello, " + self.getName());
}
```

`void` means the function returns no value. Braces enclose its body; statements
end with semicolons. Strings use double quotes. `print` writes a message to the
read-only Console and engine log. The engine provides `self`, the owner handle;
do not declare another global called `self`.

Stop and Play again after saving source changes. Compilation happens automatically;
there is no hot reload or interactive code execution in Console.

## 2. Variables and types

```angelscript
float speed = 3.5f;
int score = 0;
bool moving = true;
string label = "Player";
const float turnSpeed = 90.0f;

void Start()
{
    print(label + " is ready");
}
```

- `float`: fractional values, such as speed or elapsed seconds. `f` marks a float literal.
- `int`: whole numbers; division of integers produces an integer result.
- `bool`: `true` or `false`.
- `string`: text; `+` concatenates strings and supported scalar values.
- `const`: a value that cannot be reassigned after initialization.

A variable outside a function is module-global: it retains its value between
callbacks. Each object attachment gets its own module, even when sharing the same
source asset. Variables inside a function are local to that invocation. Globals
reset when the runtime restarts. Supported primitive/Vector3 globals can receive
explicit [Inspector overrides](gameplay-scripting.md#cross-script-calls-and-inspector-fields);
other globals remain runtime-only.

## 3. Lifecycle and time

```angelscript
void Awake() { print("Awake: self is available"); }
void Start() { print("Start: ready to update"); }
void Update(float dt) { self.rotate(0.0f, 45.0f * dt, 0.0f); }
void FixedUpdate(float dt) { /* Optional fixed-physics-step work. */ }
void Destroy() { print("Attachment stopped"); }
```

Callback names are case-sensitive and optional. `Awake` runs once when an enabled
attachment first loads on an active owner. `Start` follows before its first Update
or FixedUpdate. Inactive owners defer loading; if Awake deactivates its owner,
Start waits for reactivation without repeating Awake.

`dt` is elapsed simulation time in seconds. Multiply a per-second movement/rotation
rate by `dt`; do not assume a fixed render frame rate. Update follows playing
frames; FixedUpdate follows physics steps. Pause and owner inactivity suspend
callbacks. Destroy runs on runtime stop or attachment removal/replacement, unless
the attachment has failed. It is not an application-shutdown veto hook.

Do not use `self` in global initializers: the engine assigns it **after** global
initialization and **before** Awake. Put owner-dependent setup inside Awake/Start.

## 4. Conditions and named input

First define `MoveRight` and `MoveLeft` in **Project > Input Settings** and bind keys.

```angelscript
float speed = 5.0f;

void Update(float dt)
{
    float direction = 0.0f;
    if (Input::isButtonDown("MoveRight"))
        direction += 1.0f;
    if (Input::isButtonDown("MoveLeft"))
        direction -= 1.0f;

    if (direction != 0.0f)
        self.translate(direction * speed * dt, 0.0f, 0.0f);
    else
        print("No horizontal input");
}
```

`if` chooses a branch; `else` handles the other case. Use `==` for equality and `!=`
for inequality, not `=` (assignment). Combine conditions with `&&`, `||`, and `!`.
The `Input::` prefix selects a function in the Input namespace. `isButtonDown`
means held; `isButtonPressed` and `isButtonReleased` report input edges. Missing
bindings or disabled gameplay input return false.

The example's repeated print is for learning: remove per-frame logging in normal
gameplay. Input is not automatically wired to native CharacterController/Vehicle
components by translating the owner.

## 5. Functions and return values

```angelscript
float Clamp01(float value)
{
    if (value < 0.0f) return 0.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

void Start()
{
    float amount = Clamp01(1.5f);
    self.scale = Vector3(amount, amount, amount);
}
```

A function can take typed parameters and return a typed value. Only the reserved
lifecycle names are called automatically by the engine; call your helper functions
yourself. A helper named `Clamp01` is script code, **not** a new engine API.

## 6. Vectors are values

```angelscript
void Update(float dt)
{
    Vector3 direction(1.0f, 0.0f, 1.0f);
    Vector3 displacement = direction.normalized() * (3.0f * dt);
    self.position = self.position + displacement;
}
```

Vector3 has `x`, `y`, `z`, addition/subtraction, multiplication with a scalar on
its right, `length()`, and `normalized()`. Position and scale access the owner’s stored Transform values.
`translate(x, y, z)` adds a delta directly to the stored position. `rotate(x, y, z)` applies a local
rotation delta in degrees. These are direct transform edits, not collision-aware
movement commands.

Position and scale getters return **copies**. To edit one axis, assign the value back:

```angelscript
void Start()
{
    Vector3 position = self.position;
    position.y = 2.0f;
    self.position = position;
}
```

Do not depend on `self.position.x += 1` updating the native Transform: the property
getter returns a temporary value. Native transform mutations reject nonfinite or
out-of-bounds values and require a Transform component.

## 7. Object handles

```angelscript
GameObject@ owner;

void Awake()
{
    @owner = self;
}

void Update(float dt)
{
    if (owner is null || !owner.isAlive())
        return;
    owner.translate(0.0f, dt, 0.0f);
}
```

`GameObject@` is a reference-counted handle. `@owner = self` reassigns that handle;
`is`/`!is` compare identity, including null. A handle does not keep a destroyed
native object alive. `isAlive()` checks the original entity generation. Invalid
mutations raise an exception rather than accessing reused scene data.

Declare a typed handle (`CharacterController@ controller;`) then call
`self.GetComponent(@controller)`. The call returns bool and assigns the handle,
or null when missing. All 33 Inspector types are covered in the
[component catalog](components-scripting.md). Components have isValid/getOwner;
hierarchy methods reach parents and children. There is still no object factory,
find-by-name or prefab-spawn binding. The handle above aliases the owner.

## 8. Timers without blocking

```angelscript
float elapsed = 0.0f;
float interval = 2.0f;

void Update(float dt)
{
    elapsed += dt;
    if (elapsed >= interval)
    {
        elapsed -= interval;
        print("Two simulation seconds passed");
    }
}
```

A global timer retains elapsed time while Update returns each frame. There is no
sleep/wait/task API. A busy loop blocks execution until the watchdog aborts it;
it does not wait for the next frame. This timer example emits at most one message
per Update and uses simulation time, not wall-clock time while paused.

## 9. Loops and classes

Use bounded loops for a finite amount of work:

```angelscript
void Start()
{
    for (int i = 0; i < 3; ++i)
        print("Item " + i);
}
```

The language supports script-defined classes. They are useful helpers, not
automatically constructed engine components:

```angelscript
class Counter
{
    int value = 0;
    void Increment() { ++value; }
}

Counter counter;

void Update(float dt)
{
    if (Input::isButtonPressed("Fire"))
    {
        counter.Increment();
        print("Count: " + counter.value);
    }
}
```

Define `Fire` in Input Settings first. The engine still calls **global** lifecycle
functions. It does not instantiate a class named after the file or supply a
`Component` base class. SDK collection/math add-ons and custom native component
bindings are not automatically available merely because a language example uses them.

## 10. Errors and next steps

- Compiler messages include asset path, row and column. Fix the first error, save,
  then Stop/Play. Incorrect callback names/signatures can prevent execution.
- An exception or watchdog abort stops that attachment; unrelated scripts continue.
- Source is limited to 64 KiB per asset and 256 live attachment modules. Each
  callback/global initialization has a 10 ms / 100,000 line-callback budget.
- Use trusted project scripts. There is no hard per-script heap quota; compilation,
  native operations and teardown are not fully preemptible.
- No runtime eval, filesystem/process APIs, includes/package loader, Inspector field
  reflection, UI widgets, or reflection of every internal native member exist.

Next: [attach and export scripts](scripting.md), consult the
[complete bound API](scripting-reference.md), or open the bundled
[Spin.as](../data/examples/angelscript/Spin.as) source.

## Physics-based character movement

The earlier translate examples teach Transform values, not character physics.
For walking/jumping, use the [CharacterController FPS lesson](first-person.md):
get the component handle, submit local direction with move in FixedUpdate, and
request jump. The native controller applies velocity and gravity; no dt multiplier.
