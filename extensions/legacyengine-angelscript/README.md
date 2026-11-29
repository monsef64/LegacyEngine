# LegacyEngine AngelScript for VS Code

Editing support for the **actual LegacyEngine `.as` API**, not another game's API.
This extension works without a running game. It is not published to Marketplace;
install the VSIX locally or download the workflow/release artifact.

## Install

1. Install VS Code 1.85 or newer.
2. Run **Extensions: Install from VSIX...** and select
   `legacyengine-angelscript-0.3.0.vsix`.
3. Open the project folder. `.as` files use **AngelScript (LegacyEngine)**.
   If another extension owns `.as`, use **Change Language Mode**, or configure:

```json
{
  "files.associations": { "*.as": "legacyengine-angelscript" }
}
```

## Features

- TextMate syntax highlighting, comments, brackets, auto-closing and indentation.
- Completion for the complete engine-owned API: injected `self`, GameObject,
  Vector3, Input namespace, print and lifecycle callbacks.
- Common SDK string methods, keywords, and document-local declarations.
- Member completion for `self`, `self.position`/`scale`, and explicitly typed
  GameObject/Vector3/string variables. Hover and parameter/signature help.
- Document outline and go-to-definition for declarations in the current file.
- `asAwake`, `asStart`, `asUpdate`, `asFixedUpdate`, `asDestroy`, `asMovement` snippets.
- Immediate checks for retired callback names (with rename quick fix), self
  redeclaration, unsupported includes, source size and temporary Transform edits.
- **Real AngelScript compiler diagnostics**, including syntax, types, unknown API,
  return values and lifecycle signatures, via the companion LegacyScriptCheck.
- Debounced checks of unsaved buffers, Problems panel locations and compiler status.

## Enable real compiler diagnostics

Build the engine's companion tool:

```sh
cmake --build build --target LegacyScriptCheck --parallel 2
```

The tool ships beside the editor in engine packages. If opening the engine source
workspace, `build/LegacyScriptCheck` is found automatically (Windows: `.exe`).
For a game project, set its **absolute** path in VS Code settings:

```json
{
  "legacyengineAS.compilerPath": "/opt/LegacyEngine/LegacyScriptCheck",
  "legacyengineAS.checkOnChange": true,
  "legacyengineAS.compilerTimeout": 5000
}
```

On Windows use an escaped path such as `C:\\LegacyEngine\\LegacyScriptCheck.exe`.
Keep the tool beside its packaged runtime DLLs. Use a checker from the same engine
revision as the player. Run **LegacyEngine: Check AngelScript** to check manually.
Missing tool? The status bar explicitly says **checker not configured**; basic
checks remain, but they are not a replacement for the compiler.

The checker consumes source on stdin and emits newline records
`severity<TAB>row<TAB>column<TAB>message`, with 1-based positions and severity
0/error, 1/warning, 2/information. Exit 0 means no compiler errors, 1 means errors.
It registers the exact runtime API and injects self, but **never initializes script
globals or executes callbacks**. Invalid lifecycle signatures currently point to
line 1; the runtime/compiler supplies exact locations for ordinary compiler errors.

## Safety and limitations

Native processes only run in trusted file workspaces. Review executable paths
before trusting a project. Source is passed without a shell, bounded to the engine's
64 KiB limit; child output is bounded, checks time out and stale results are discarded.
Disabling checkOnChange leaves save/manual checks enabled. Editing features work
in Restricted Mode without launching the checker.

The native compiler provides authoritative language/type diagnostics. Completion
and document navigation use a lightweight declaration index, **not a complete
semantic language server**: inference through arbitrary expressions, overload
ranking, class-member completion, scope-perfect navigation, cross-file references,
rename refactoring and semantic formatting are not implemented. The engine itself
does not provide includes or shared script modules.

Not a debugger: no breakpoint adapter, stepping or watch expressions. Runtime
exceptions and watchdog messages still appear in the engine Console/log during
Play. A compile-clean script can still fail at runtime (for example a null handle
or missing Transform). Compilation is not a secure hostile-code sandbox.

## Build the VSIX

Requires Node.js 22+ and npm. From this directory:

```sh
npm ci --ignore-scripts
npm run package
```

No production npm dependencies are included. The packaging dependency's minimatch
is overridden to a patched release; retain that override when updating vsce.
Use the repository's extension launch configuration with F5 to open an Extension
Development Host. Compiler/runtime debugging is a separate native workflow.

The extension is GPL-2.0-only. See LICENSE. Engine API metadata is in `src/api.json`;
update it with `src/scripting/angel_runtime.cpp` when native bindings change.

## Engine components

The catalog now includes typed output-handle GetComponent overloads and supported properties/commands for
all 33 Inspector component types. Declare `CharacterController@ controller;`, call `self.GetComponent(@controller)`,
then type `controller.` for movement/jump/grounded completions.
Explicitly typed local handles are recognized; arbitrary
expression inference is still not provided. Use the current engine/checker build.
Component metadata/reference is generated with `python3 tools/generate_component_bindings.py`;
this also updates both editors' API catalogs. Missing components assign null to the output handle and return false.


## Gameplay services (0.3.0)

Namespace completion/signatures include Physics, Scene, Levels, Tasks, Events and
SaveData, plus RayHit, scene-object methods and contact/mouse/playback callbacks.
Inspector fields support explicit primitive/Vector3 global overrides. Use the
matching engine/checker build; see `docs/gameplay-scripting.md` for limits/lifecycles.
No gameplay UI, eval, internal editor or pre-quit hooks are exposed.
