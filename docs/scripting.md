# Luau scripting

LegacyEngine embeds the official native Luau VM and compiler (not LuaJIT).
Attach a **Luau Script** component and choose a project asset ending in `.luau`,
`.lua`, or `.ls`. New scripts are created as `.luau`. The integrated editor is
the default; Code and Zed remain external-editor alternatives.

```lua
global number speed = 2

function onStart()
    print(self.name)
end

function onUpdate(dt)
    self:rotate(0, speed * dt, 0)
end

function onDestroy()
end
```

`global number speed` is LegacyEngine's Inspector field declaration syntax,
preprocessed before native Luau compilation. Inspector overrides apply before
`onStart`. Luau typed locals, functions and interpolated strings are supported.
This declaration syntax is separate from Luau's `export type` syntax.

Lifecycle uses the legacy `on…` names: `onStart`, `onUpdate(dt)`,
`onFixedUpdate(dt)`, `onDestroy`, and the collision, mouse, level, animation,
audio and navigation notifications exposed by the bindings. `self` refers to
the owning object. Cooperative `task(function() ... end)` and `wait(seconds)`
are supported; an execution budget interrupts runaway code.

The integrated completion catalog is maintained in `data/luau-api.json`.
`LegacyScriptCheck` reads source from standard input and reports compiler
syntax diagnostics without executing it. It does **not** provide semantic
Luau type analysis or validate all engine API calls.

Gameplay UI, runtime source evaluation, and pre-quit interception remain
removed. The diagnostic console is not a gameplay scripting console.

## Verification status

A native manual walkthrough exercises compilation, typed Luau, Inspector value
and object-reference overrides, events, level notifications, tasks, lifecycle,
and project serialization. Full desktop/OpenGL and MinGW-w64 verification and
a complete gameplay-service parity audit are still pending. In the editor,
the Game view shares the UI loop; standalone frame pacing cannot independently
pace the embedded Game view.
