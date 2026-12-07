# Lua scripting (LuaJIT)

LegacyEngine embeds LuaJIT 2.1 using Lua 5.1 source syntax, without source preprocessing.
See [migration and runtime restrictions](luajit.md).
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
variables stay private. A conservative token scanner reads simple single-assignment literal initializers, without executing source,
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
Inspector textbox. Drag scripts into the Lua Script asset slot; other component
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
language extensions. Ordinary Lua locals work; Luau types and interpolated strings do not.

The integrated editor provides syntax diagnostics and API/member completion.
The old Luau VS Code companion has been removed; see [external editors](vscode.md). The engine's `LegacyScriptCheck` compiles unchanged
source without executing it and does not provide semantic API analysis.

Gameplay UI, runtime source evaluation and pre-quit interception remain excluded.
The [full reference](scripting-reference.md) documents the current completion
catalog and its pending binding-parity audit. Manual execution and syntax checks
are not substitutes for full desktop/OpenGL and MinGW-w64 runtime verification.

## Engine service namespaces

Engine services use uppercase initial names, including `Color` and `Debug` (the old
lowercase engine aliases were removed). Standard Lua libraries such as `math` are
unchanged. See [Time and Discord Rich Presence](time-and-discord.md) for all Time
calendar/tick functions, constants and opt-in DiscordRPC setup.

## Empty typed Inspector slots

LuaJIT does not support Luau type assertions. Optional Inspector hints are plain
comments consumed only by the editor's static field scanner:

```lua
-- @export body RigidBody
body = nil
-- @export sound AudioClip
sound = nil
target = nil -- without a hint, nil defaults to a GameObject slot
```

Use one `-- @export name Type` comment for a direct top-level `name = nil`
assignment. Built-in component/reference and asset types are accepted; arbitrary
aliases and executable expressions are not. Locals remain private. Overrides are
applied after initialization and before `onStart`, as before.
