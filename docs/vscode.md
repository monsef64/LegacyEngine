# VS Code AngelScript support

The **LegacyEngine AngelScript** extension provides `.as` highlighting, API
completion, hover/signature help, lifecycle snippets, document navigation,
quick fixes and diagnostics. It uses the engine's own compile-only companion
for real syntax/type errors; it does not assume APIs from another engine.

## Install

Download the `legacyengine-angelscript` VSIX artifact from the packaging workflow
or a release that includes it. In VS Code run **Extensions: Install from VSIX...**.
The extension is not currently published to Marketplace.

Open your game project folder. If another extension claims `.as`, choose
**AngelScript (LegacyEngine)** in the language selector, or set:

```json
{
  "files.associations": { "*.as": "legacyengine-angelscript" }
}
```

## Compiler diagnostics

Engine packages include **LegacyScriptCheck** beside the editor. For a game project,
set its absolute path in VS Code settings:

```json
{
  "legacyengineAS.compilerPath": "/opt/LegacyEngine/LegacyScriptCheck",
  "legacyengineAS.checkOnChange": true,
  "legacyengineAS.compilerTimeout": 5000
}
```

On Windows select `LegacyScriptCheck.exe` using a JSON-escaped path. Keep its runtime
DLLs beside it. Source workspaces automatically search `build/` and the workspace
root. To build the tool: `cmake --build build --target LegacyScriptCheck`.

Edits are checked after a short idle period, including unsaved buffers. Save/manual
checks also work. Errors appear in Problems and as underlines; the status bar reports
whether the checker ran. Run **LegacyEngine: Check AngelScript** manually. If the tool
is absent, the extension clearly reports that only lightweight checks are available.
Use the checker matching your engine revision to avoid API mismatches.

The checker uses the real VM's binding registrations, injected self and lifecycle
validation, without initializing globals or executing callbacks. It catches invalid
syntax/types, unknown methods, unsupported APIs, and callback signatures. Runtime
exceptions (null/dead owners, missing Transform, execution-budget aborts) still
require Play and appear in the engine Console/log, not as static compiler errors.

## Editing features

- Type `self.` or `Input::` for engine API completion.
- Explicitly typed Vector3/GameObject/string locals get member suggestions.
- Hover a bound name for its declaration and usage notes; use parameter hints in calls.
- Use `asAwake`, `asStart`, `asUpdate`, `asFixedUpdate`, `asDestroy`, or `asMovement` snippets.
- Outline/go-to-definition use current-document declarations.
- Old prefixed callbacks have a rename quick fix. Transform temporary edits such as
  `self.position.x = 1` warn that a whole Vector3 must be assigned back.

Completion/navigation use a lightweight declaration index: arbitrary-expression
inference, full user-class completion, scope-perfect resolution, cross-file
references, rename refactoring and a semantic formatter are not implemented.
Native compiler diagnostics provide full language/type checking independently of
that index. No breakpoint debugger/stepping/watch adapter is included.

## Trust and development

Only trusted file workspaces may launch the native checker. In Restricted Mode,
syntax/editing/basic checks remain available. Processes use no shell, have a timeout
and bounded output, and stale results are ignored. Review executable paths before
trusting projects; compilation is not a secure hostile-code sandbox.

To package locally, install Node.js 22+, then run from
`extensions/legacyengine-angelscript`:

```sh
npm ci --ignore-scripts
npm run package
```

Use F5 with that extension directory open to launch an Extension Development Host.
See the [extension README](../extensions/legacyengine-angelscript/README.md),
[Learn AngelScript](learn-angelscript.md), and [API reference](scripting-reference.md).

Using Zed instead? See [Zed AngelScript support](zed.md). Both editors use the
same native compile-only checker and canonical engine API definitions.
