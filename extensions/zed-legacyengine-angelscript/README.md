# LegacyEngine AngelScript for Zed

Zed language extension for LegacyEngine's `.as` scripts. Includes a pinned, actual
AngelScript Tree-sitter grammar and a dependency-free Node.js language server.
Not published in Zed's extension registry yet; install as a development extension.

## Install

1. Install a current Zed version with Tree-sitter language ABI 15 support, Node.js
   **22+** on PATH, and Rust through rustup (needed to build development extensions).
2. Clone/download LegacyEngine and run **zed: install dev extension** in Zed's
   command palette. Select `extensions/zed-legacyengine-angelscript`.
3. Open a `.as` file; choose **AngelScript (LegacyEngine)** if another extension owns
   that suffix. Optional user settings:

```json
{
  "languages": {
    "AngelScript (LegacyEngine)": {
      "language_servers": ["legacyengine-as"],
      "tab_size": 4
    }
  }
}
```

Zed builds the Rust adapter to WASM and fetches the grammar at the pinned revision.
The adapter embeds the language server/API data in its WASM, writes them into Zed's
extension working directory and launches Node. No npm install or runtime npm
dependencies are needed. Keep the source extension directory for dev rebuilds.

## Real compiler errors

Build `LegacyScriptCheck` from the matching engine revision or use the executable
beside the editor in the engine distribution. Put this in **your user settings**,
with a trusted absolute executable path:

```json
{
  "lsp": {
    "legacyengine-as": {
      "initialization_options": {
        "compilerPath": "/opt/LegacyEngine/LegacyScriptCheck",
        "compilerTimeout": 5000,
        "checkOnChange": true
      }
    }
  }
}
```

On Windows use `C:\\LegacyEngine\\LegacyScriptCheck.exe`, keeping packaged runtime
DLLs beside the executable. On macOS a native checker build is required; Linux/
Windows engine binaries are not macOS binaries. Restart the language server after
changing initialization options. Source build: `cmake --build build --target LegacyScriptCheck`.

Checks run after a 500 ms idle delay and on save, including unsaved source buffers.
Real SDK syntax/type errors and lifecycle signature errors appear as diagnostics.
The checker does not initialize globals or execute callbacks. Without compilerPath,
only lightweight checks run; the language-server log reports this explicitly. Use
**dev: open language server logs** to investigate checker startup failures.

The server never discovers or launches a binary from a project automatically.
Native checks require an explicit absolute path; review paths and project trust
before enabling them. Processes use no shell, bound input/output, cancel stale
jobs and time out. Compilation is not a secure hostile-code sandbox.

## Features

- AngelScript syntax highlighting, bracket matching, indentation and grammar outline.
- Engine API completion: self, GameObject, Vector3, Input and print.
- Common SDK string members, explicitly typed locals and current-file declarations.
- Hover docs, signature help, go-to-definition and LSP document symbols.
- Completion snippets: asAwake, asStart, asUpdate, asFixedUpdate and asDestroy.
- Old callback-name diagnostics with rename quick fix; injected-self, unsupported
  include, source-size and Transform-copy checks.
- Native compiler diagnostics through the same LegacyScriptCheck used by VS Code.

Like the VS Code extension, completion/navigation use a lightweight declaration
index, not full semantic inference/refactoring. Full class-member inference,
cross-file references, rename refactoring and formatting are not implemented.
The engine does not support includes/shared script modules. Runtime errors still
appear in the engine Console/log. No breakpoint debugger, stepping or watches.

## Maintainers

`server/server.cjs` speaks standard LSP/JSON-RPC over stdio (UTF-16 positions, full
buffer synchronization). Its stdout is protocol-only. Editor API metadata is
copied from the VS Code extension by `python3 tools/sync_angelscript_editors.py`.
Run that after changing canonical API definitions and rebuild the Zed extension.

For an optional local build, use `cargo build --release --target wasm32-wasip1`
after installing that Rust target. Normal dev installation lets Zed build it.
This coding environment verified the Node server separately; the Rust/WASM build,
grammar loading in Zed and desktop interactions need target-editor verification.

GPL-2.0-only (LICENSE). The pinned upstream grammar and copied highlight queries
use BSD-3-Clause (GRAMMAR-LICENSE). They describe the language broadly, including
constructs not enabled by this engine; compiler diagnostics remain authoritative.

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
