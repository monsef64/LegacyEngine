# Lua/Luau scripting

LegacyEngine embeds the official native Luau compiler and VM. Scripts use ordinary
Lua/Luau syntax, without custom keywords, annotations or source preprocessing.
Attach a **Script** component and select `.luau`, `.lua` or `.ls` source.
The script editor is the default; Code and Zed are external alternatives.

```lua
speed = 3
body = self:getComponent(RigidBody)
local elapsed = 0

function onUpdate(dt)
    elapsed = elapsed + dt
    if body then body:setVelocity(Vector3(speed, 0, 0)) end
end
```

## Inspector globals

Ordinary direct top-level global assignments expose supported defaults. `local`
variables stay private. The engine reads the real Luau AST without executing source
to discover number, boolean, string, nil-reference, `Vector3(...)`, asset-constructor
and component-lookup defaults. Functions, general tables, dynamic expressions and
assignments inside functions/conditional blocks are not Inspector declarations.

Fields appear automatically beneath the Script asset assignment. Edit a field
directly to store an instance value. Right-click a field and choose **Reset to
source default** to restore source behavior. Top-level source executes
normally first; only explicit overrides are applied afterward, before `onStart`.
Read overridden values in callbacks, not in top-level derived initializers.

`target = nil` exposes an optional GameObject slot. For a component reference use
`body = self:getComponent(RigidBody)`; its source default can be nil if absent.
String globals can receive asset/script paths by dragging from Assets onto their
Inspector textbox. Drag scripts into the Luau Script asset slot; other component
asset slots accept matching file types. References accept matching Hierarchy objects.
Paths are project-relative and drops are validated against the asset root.

## Access another object's Script

```lua
target = nil -- Inspector GameObject override: drag the other object here
local otherScript

function onStart()
    if target then
        otherScript = target:getScript("MyBoy_iirwue")
    end
    if otherScript then
        print(otherScript.health)
        otherScript:takeDamage(10)
    end
end
```

Attach `MyBoy_iirwue.luau` to the target. Names preserve case and underscores;
use the filename stem, not its folder path. An optional source extension is also
accepted. Lookup is scoped to that object, so separate objects using the same file
still have independent state. Missing/disabled scripts return nil.

Public global functions and scalar globals are accessible; `local` values stay
private. Calls support nil, booleans, finite numbers and strings up to 4096 bytes,
with at most eight arguments/results. Tables, vectors and object/component handles
are not transferred. A colon call removes the proxy receiver: define the target
function as `function takeDamage(amount)`, not as a method expecting another self.
Underscore-prefixed members and reserved runtime/lifecycle entry points are blocked.

Scripts in the startup batch initialize before any onStart runs, allowing lookup
from onStart regardless of creation order. Relative onStart order is unspecified;
read source defaults/Inspector overrides, not state another onStart must produce.
Do not depend on cross-object access in top-level initializers.

Cached proxies validate object generation, attachment and enabled/active state on
every access. Access after destruction/disable raises a script error, rather than
using a dangling VM. Re-resolve for interactions when the target may have changed.
Cross-script calls are synchronous, cannot yield, and reject cyclic/reentrant VM
calls; they have instruction, frame-call and nesting limits. Static LSP proxy types
remain dynamic (`any`). Examples: `ScriptAccess.luau` and `MyBoy_iirwue.luau`.

## Runtime and tools

Lifecycle uses `onStart`, `onUpdate(dt)`, `onFixedUpdate(dt)`, `onDestroy` and the
native contact/mouse/playback/navigation/level notifications. `self` is the owner.
`task(function() ... end)` and `wait(seconds)` are cooperative engine calls, not
language extensions. Normal Luau locals, types and interpolated strings work.

The [VS Code companion](vscode.md) adds engine definitions to Luau Language Server;
it does not rewrite scripts. The engine's `LegacyScriptCheck` compiles unchanged
source without executing it and does not provide semantic API analysis.

Canvas UI is scene-persistent and authored with RML/RCSS assets; arbitrary RML
elements do not expose a Luau event bridge. Runtime source evaluation and pre-quit
interception remain excluded. See the [Canvas UI guide](game-ui.md). The [full reference](scripting-reference.md) documents the current completion
catalog and its pending binding-parity audit. Manual execution and syntax checks
are not substitutes for full desktop/OpenGL and MinGW-w64 runtime verification.

## Engine service namespaces

Engine services use uppercase initial names, including `Color` and `Debug` (the old
lowercase engine aliases were removed). Standard Luau libraries such as `math` are
unchanged. See [Time and Discord Rich Presence](time-and-discord.md) for all Time
calendar/tick functions, constants and opt-in DiscordRPC setup.

## Empty typed Inspector slots

Standard Luau type assertions can declare an initially empty global slot:

```lua
body = nil :: RigidBody?
target = nil :: GameObject?
bigNoAnim = nil :: AnimationClip?
sound = nil :: AudioClip?
texture = nil :: Texture?
prefabToSpawn = nil :: Prefab?
otherAsset = nil :: Asset?
```

These are ordinary global assignments, not custom declarations. Click Override
in Inspector to assign through the reference or asset picker/drop zone. Components
use matching-owner hierarchy filtering; assets use their matching file filters.
The slot remains nil without an override. Clearing an asset override also binds
nil for these initially-nil slots; removing the override restores source behavior.
Overrides still apply after top-level execution and before onStart.

`AnimationClip`, `AudioClip`, `Texture`, `Prefab` and `Asset` are exported tooling
type aliases for path strings, not asset object classes. Runtime APIs such as
`playClip` and `spawn` consume the assigned path. Generic Asset accepts any valid
project asset file; other asset slots filter their extensions. Nil guards are
necessary before passing an optional path to an API that requires a string.

The engine reads direct optional built-in type names, or a two-way union such as
`nil :: (RigidBody | nil)`. It does not resolve custom aliases, module-qualified
types, generic types, multi-type unions or non-nil asserted expressions for this
empty-slot discovery. Locals stay private. `bigNoAnim :: AnimationClip?` alone is
not a declaration: the `= nil` assignment is required. Existing untyped `target =
nil` still exposes a GameObject slot. Example: `data/examples/luau/EmptyInspectorSlots.luau`.
