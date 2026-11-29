# AngelScript

AngelScript is the engine's embedded scripting language. New scripts use `.as` files.
Start with [Learn AngelScript](learn-angelscript.md) for language basics and practical lessons.

## Quick start

1. In Assets, open **Create > AngelScript (.as)** to create a spinning-object example,
   or import `data/examples/angelscript/Spin.as` from the repository.
2. Double-click the `.as` asset to open the default Integrated Editor. Choose
   Integrated Editor, Code or Zed in **Settings → Editor Settings → Code editor**.
   The [integrated authoring guide](editor.md#code-editor-preference) covers diagnostics,
   completion and unsaved buffers; [VS Code support](vscode.md) is also available.
3. Select a GameObject with a Transform. In Inspector choose **Add Component >
   AngelScript**, then choose the `.as` asset with its asset picker.
4. Press Play. The source compiles automatically; `print()` output and compiler/runtime
   errors appear in the read-only Console and engine log.
5. Stop and Play again after editing source. Source-file changes are not hot-reloaded.

One enabled `.as` attachment is supported per object in this initial integration.
Multiple objects can share an asset, but each attachment has an isolated module and
its own global variable values. The engine provides `GameObject@ self`; do not
redeclare it. Entry points are global functions, not methods on a script class.

```angelscript
float speed = 90.0f;

void Awake()
{
    print("Awake: " + self.getName());
}

void Start()
{
    print("Started: " + self.getName());
}

void Update(float dt)
{
    self.rotate(0.0f, speed * dt, 0.0f);
}

void Destroy()
{
    print("Stopped");
}
```

## Lifecycle

- `void Awake()` runs once when an enabled attachment is first loaded on an active
  object, after self is assigned. Inactive objects defer loading/Awake until active.
- `void Start()` runs once after Awake, when the object is active, before its first
  Update/FixedUpdate. Newly loaded modules awaken before the pending Start pass.
  If Awake deactivates its owner, Start waits for reactivation; Awake is not repeated.
- `void Update(float dt)` runs per playing frame, with a capped frame delta.
- `void FixedUpdate(float dt)` runs before a native fixed physics step.
- `void Destroy()` runs when the attachment is removed/replaced or the runtime stops.
  If its object is already destroyed, transform/name/active mutations are unavailable.
- Missing callbacks are allowed. Incorrect lifecycle signatures produce an error.
- Pause and inactive objects freeze callbacks, retaining module globals. Re-enabling
  a disabled script component starts a new module. Stop/Play resets globals.
- Compile errors, exceptions and aborted callbacks stop the affected attachment,
  not every script. Stop/Play to retry. A failed attachment does not run Destroy.
- Top-level/global initializers must not use `self`: its handle is assigned after
  initialization, before Awake. Put object setup in Awake or Start.

## Named input

Create a `MoveRight` action in **Project > Input Settings**, then bind a key or
controller button. The scripting bridge uses the engine's focus/input gating.

```angelscript
float speed = 5.0f;

void Update(float dt)
{
    if (Input::isButtonDown("MoveRight"))
        self.translate(speed * dt, 0.0f, 0.0f);

    if (Input::isButtonPressed("Jump"))
        print("Jump pressed");
}
```

`isButtonDown` means held, `isButtonPressed` means a press edge, and
`isButtonReleased` means a release edge. Fixed callbacks use fixed-step input edges.
Configure the referenced actions first; missing/disabled actions return false.
Raw input is also available under `Input::`: keyboard/mouse/gamepad pressed,
held and released queries accept names or numeric SDL codes. Mouse position,
motion, wheel and stick helpers return `Vector3` with `z = 0`. Use
`Input::getInputAxis` / `Input::getInputVector` for project actions. Cursor capture,
visibility requests and state queries are available; unfocused gameplay input
returns neutral values. See the [full addition inventory](angelscript-parity-additions.md).

Transform movement is direct, not a collision-aware character-controller command.

## Transform values and handles

Positions/scales are value copies. Edit a copy and assign it back:

```angelscript
void Update(float dt)
{
    Vector3 p = self.position;
    p.x += 2.0f * dt;
    self.position = p;
}
```

Coordinates are world-space; rotation deltas use local axes and degrees. Engine
hierarchy synchronization runs after callbacks. `self.isAlive()` checks the native
entity generation. Handles do not keep destroyed scene objects alive; invalid
object mutations raise a script exception instead of dereferencing stale data.

## Saving and exports

The AngelScript component's source path, enabled flag and typed field overrides are saved in JSON projects,
levels and prefabs. Duplicate/copy-object, undo snapshots and prefab cloning preserve
these settings. Files containing AngelScript use JSON format version 28; older
editors reject them rather than silently dropping the new component. Runtime VM state and live global values are not serialized. Explicit
[Inspector overrides](gameplay-scripting.md#cross-script-calls-and-inspector-fields)
are authored settings, stored separately and applied before Awake.

Fresh game exports include `.as` assets referenced by components and compile their
source in the standalone player, using the same runtime/bindings as Play. This first
version ships source, not precompiled bytecode. Re-export with the updated editor
and player template; old executables do not acquire AngelScript support automatically.

## Limits and scope

- Source files are project-relative `.as` assets, at most 64 KiB each.
- At most 256 live attachment modules. Compiler/print messages are rate-limited.
- Each callback/global-initializer execution uses a 10 ms wall-clock / 100,000
  line-callback budget, with a bounded script call stack. This is not a guarantee
  about total frame time or a substitute for efficient scripts.
- Only the API in the [reference](scripting-reference.md) is bound. No OS/process,
  filesystem, native-module loading, runtime eval, include resolver or script
  package loader is exposed. Strings are supplied by the SDK standard-string add-on.
- This is for **trusted project scripts**, not hostile downloaded code: there is
  no hard per-script heap limit, and native operations/compilation/teardown are not
  fully preemptible by the callback watchdog.
- [All 33 Inspector component types](components-scripting.md) have existing-component
  output-handle lookups and a reviewed property/command surface. No automatic
  script-class construction or runtime add/remove component API.
- [Gameplay services](gameplay-scripting.md) provide callbacks, scene/prefab
  operations, physics queries, tasks/waits/events, cross-script calls, typed
  Inspector overrides, level requests and bounded persistent save records.
- [VS Code](vscode.md) and [Zed](zed.md) provide editing support and native compile
  diagnostics. Runtime breakpoint debugging is not provided.

## Compatibility and callback names

Older scripting formats and custom Inspector fields are not automatically converted.
Back up older projects before resaving: retired script component data is discarded.
Existing source assets are left on disk but are not executed as AngelScript.

Callback names are case-sensitive: `Awake`, `Start`, `Update`, `FixedUpdate`, `Destroy`.
Earlier on-prefixed callback names produce a rename diagnostic, not a compatibility alias.

For collision-aware FPS movement, use the [CharacterController example](first-person.md),
not direct transform translation.
