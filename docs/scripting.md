# Lua/Luau scripting

LegacyEngine embeds the official native Luau compiler and VM. Scripts use ordinary
Lua/Luau syntax, without custom keywords, annotations or source preprocessing.
Attach a **Luau Script** component and select `.luau`, `.lua` or `.ls` source.
The integrated editor is the default; Code and Zed are external alternatives.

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

Click **Inspect script fields**, then **Override name** in Inspector to author a
value. Removing an override restores source behavior. Top-level source executes
normally first; only explicit overrides are applied afterward, before `onStart`.
Read overridden values in callbacks, not in top-level derived initializers.

`target = nil` exposes an optional GameObject slot. For a component reference use
`body = self:getComponent(RigidBody)`; its source default can be nil if absent.
String globals can receive asset/script paths by dragging from Assets onto their
Inspector textbox. Drag scripts into the Luau Script asset slot; other component
asset slots accept matching file types. References accept matching Hierarchy objects.
Paths are project-relative and drops are validated against the asset root.

## Runtime and tools

Lifecycle uses `onStart`, `onUpdate(dt)`, `onFixedUpdate(dt)`, `onDestroy` and the
native contact/mouse/playback/navigation/level notifications. `self` is the owner.
`task(function() ... end)` and `wait(seconds)` are cooperative engine calls, not
language extensions. Normal Luau locals, types and interpolated strings work.

The [VS Code companion](vscode.md) adds engine definitions to Luau Language Server;
it does not rewrite scripts. The engine's `LegacyScriptCheck` compiles unchanged
source without executing it and does not provide semantic API analysis.

Gameplay UI, runtime source evaluation and pre-quit interception remain excluded.
The [full reference](scripting-reference.md) documents the current completion
catalog and its pending binding-parity audit. Manual execution and syntax checks
are not substitutes for full desktop/OpenGL and MinGW-w64 runtime verification.
