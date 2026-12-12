# VS Code and Luau Language Server

The script editor remains the default. Select VS Code in external-editor
preferences and install its `code` launcher to open scripts externally.

## Setup

Install `legacyengine-luau-0.1.0.vsix` with **Extensions: Install from VSIX…**.
The companion depends on **Luau Language Server** (`JohnnyMorganz.luau-lsp`,
1.70.1 or newer recommended). The [companion workflow](../.github/workflows/luau-vscode.yml)
provides a VSIX artifact; it is not currently on Marketplace.

Open the project root and run **LegacyEngine: Configure Luau Language Server**.
After confirmation it merges workspace settings, selects `standard` (not Roblox),
disables sourcemaps, associates `.luau`/`.lua`/`.ls`, and supplies engine and project
definitions in `.legacyengine/luau/`. Unrelated settings/packages are retained.
Trusted local workspaces only; multi-root commands prompt for a folder.

## Standard Lua/Luau globals

```lua
speed = 3
body = self:getComponent(RigidBody)
local elapsed = 0

function onUpdate(dt: number)
    elapsed += dt
    if body then body:setVelocity(Vector3(speed, 0, 0)) end
end
```

There is no modified syntax or source conversion. Supported direct top-level global
defaults are Inspector fields; `local` values remain private. The engine discovers
fields through its native AST. Source defaults execute normally; explicit Inspector
overrides apply afterward, before `onStart`. See [scripting](scripting.md).

The companion's lightweight scanner indexes ordinary scalar assignments, nil,
vector/asset constructors and component lookups. It ignores locals, comments,
strings and nested blocks. Complex/multiline/multiple-assignment constructs may
not be indexed; the native AST Inspector is authoritative. Same-named fields with
different types use workspace-wide unions. Prefer distinct names/separate workspaces
for precise inference. Save changes to refresh project definitions automatically;
**LegacyEngine: Refresh Inspector Definitions** also refreshes manually. Restart
Luau Language Server if it has not reloaded changed definitions. Generated
`.d.luau` files are tooling declarations, not executable or attachable scripts.

## Coverage

Typed `self:getComponent(Type)` and object parent/child searches cover 34 tokens.
Selected component fields/commands, transforms, input, levels, audio, tasks/events,
persistence, screen/files and legacy callback snippets are supplied. This is an
explicit subset, not an exhaustive API audit. Global component helpers and
cross-script calls remain dynamic. Read-only native properties, bounds and object
lifetime are not fully enforced by the type definitions.

Non-VS-Code clients can load the [engine definition file](../extensions/legacyengine-luau/definitions/legacyengine.d.luau)
and select the standard platform; per-project global definitions need separate
configuration. See the [companion README](../extensions/legacyengine-luau/README.md).

Native definition analysis and runtime overrides were manually verified. Interactive
VS Code installation, completion UI and reload behavior still need desktop checks.
The separate `LegacyScriptCheck` tool compiles unchanged source but does not perform
semantic API/type analysis. Legacy generated-UI events use existing `on`/`off`/`emit`
bindings; arbitrary RML Canvas elements have no Luau event bridge. Runtime source
evaluation and pre-quit APIs remain absent.
