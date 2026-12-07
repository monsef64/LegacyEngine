# LegacyEngine Luau

Companion for **Luau Language Server** (`JohnnyMorganz.luau-lsp`, 1.70.1 or newer
recommended). It supplies engine definitions, project globals and callback snippets.
The upstream extension supplies the language server. No source rewriting or custom
Lua/Luau syntax is used.

## Setup

Install `legacyengine-luau-0.1.0.vsix` using **Extensions: Install from VSIX…**.
VS Code also installs the language-server dependency. The companion is not currently
on Marketplace; the Luau VS Code companion workflow produces a VSIX artifact.

Open the project root and run **LegacyEngine: Configure Luau Language Server**.
Confirm setup to merge workspace settings, select the `standard` platform, disable
Roblox sourcemaps, associate `.luau`/`.lua`/`.ls` and register definition files.
Unrelated settings and packages are preserved. Trusted local-filesystem workspaces
only; multi-root commands prompt for a project folder. Setup is opt-in.

## Inspector globals

```lua
speed = 3
body = self:getComponent(RigidBody)
target = nil
local elapsed = 0

function onUpdate(dt: number)
    elapsed += dt
    if body then body:setVelocity(Vector3(speed, 0, 0)) end
end
```

Use ordinary global assignments. Locals are private. The engine's native AST
recognizes supported direct top-level defaults without executing source. Explicit
Inspector overrides apply after top-level execution, before onStart; source values
are not rewritten. Runtime objects/assets remain normal API calls and strings.

Save scripts to refresh `.legacyengine/luau/inspector.d.luau`; use **LegacyEngine:
Refresh Inspector Definitions** manually when needed. Restart Luau Language Server
if it does not reload changed definitions. Never execute/attach generated `.d.luau`
files. They are language-server definitions, not gameplay source.

## Coverage and limits

- Typed self, vectors/rotations, object transforms/hierarchy and factories.
- 34 component tokens with typed object-method component lookups and parent/child searches.
- Selected component fields/commands, input, navigation, animation, audio,
  tasks/events, levels, screen, persistence, files and on… callback snippets.
- `leScript`, `leExport` (ordinary assignment), `leTask` and callback snippets.

Definitions cover an explicit subset, not the entire native API. Global
getComponent/addComponent helpers and cross-script calls return any; prefer object
methods for inference. Read-only properties, bounds and lifetimes are not all
statically enforced. No gameplay UI, runtime eval or pre-quit APIs are supplied.

The lightweight project scanner recognizes simple single-line global defaults,
ignoring locals/comments/strings/nested blocks. Complex, multiline or multiple
assignments may not be indexed; the engine's native AST remains authoritative.
Workspace-wide same-named globals become unions; use distinct names/separate
workspaces for precision. Unsaved changes are not indexed; oversized files are
skipped and workspaces above 10,000 scripts rejected. Static definitions cannot
prove Inspector assignment or runtime object lifetime.

Other LSP clients can load definitions/legacyengine.d.luau using the standard
platform. Per-project globals require their own definitions.

## Packaging and verification

No runtime npm dependencies or build step. Package with
`npx @vscode/vsce@3.6.2 package --no-dependencies`. Use an Extension Development Host
with this directory as --extensionDevelopmentPath for interactive checks.
Native definition analysis, valid/invalid member probes, scanner probes and runtime
Inspector override execution were manually checked. Interactive installation,
completion UI and reload behavior need desktop verification. No automated tests
or test targets are included.

## Time and Discord RPC

Definitions include uppercase `Color` and `Debug` namespaces, all Time system/UTC
calendar and tick functions and constants, and the project-opt-in DiscordRPC fields,
refresh and status API. Engine namespaces use uppercase initial letters; standard
Luau libraries such as `math` remain lowercase. Old engine `color`/`debug` aliases
were removed. Discord transport/platform limits are in the engine's
`docs/time-and-discord.md`; definitions cannot guarantee a running Discord client.

## Empty typed globals

Use `body = nil :: RigidBody?` or `clip = nil :: AnimationClip?` for initially empty
Inspector slots with standard Luau assertions. Asset/Texture/AudioClip/AnimationClip/
Prefab are exported path-string type aliases. The project scanner indexes simple
single-line `nil :: Type?` forms as optional globals; the native Inspector additionally
accepts a direct type-or-nil union. Locals remain private. Refresh generated project
definitions after saving and reinstall the rebuilt VSIX to receive new type aliases.
