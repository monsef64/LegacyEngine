# Zed AngelScript support

The repository includes a Zed extension at `extensions/zed-legacyengine-angelscript`.
It provides AngelScript Tree-sitter highlighting, brackets/indentation, outline,
API completion, hover/signature help, local definition navigation and diagnostics.

## Install as a development extension

Install current Zed, Node.js 22+ on PATH and Rust through rustup. Run
**zed: install dev extension** and select the extension directory. Zed builds its
WASM adapter and downloads the pinned grammar. The extension is not yet published
to Zed's registry. Choose **AngelScript (LegacyEngine)** for `.as` files if necessary.

## Enable native compiler checking

Configure a trusted absolute path in Zed's **user settings**:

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

Use the checker beside the editor in an engine package, or build it with
`cmake --build build --target LegacyScriptCheck`. On Windows use a JSON-escaped
`.exe` path. Keep its packaged DLLs beside it. Restart the language server after
changing settings and use **dev: open language server logs** for startup errors.
The native checker must match your engine revision and operating system.

Unsaved buffers are checked after a short idle period and on save. The checker
uses the runtime's registrations without executing globals or callbacks. Syntax,
types, unknown methods and lifecycle signatures are checked by the real SDK.
Without compilerPath, basic diagnostics remain, and the server logs that native
checking is unavailable. No binary is automatically launched from a project.

## Editing and limitations

Type `self.`, `Input::`, or a typed Vector3 local followed by `.` for suggestions.
Hover bound names, use parameter hints, or insert lifecycle functions with the
`asAwake`/`asStart`/`asUpdate`/`asFixedUpdate`/`asDestroy` completion snippets.
Old prefixed callbacks have a rename quick fix; Transform-copy edits warn about
assigning a whole Vector3 back.

Completion/navigation use a lightweight current-file declaration index, not full
semantic class inference, cross-file references or rename refactoring. No formatter
or runtime breakpoint debugger is included. Runtime exceptions/watchdog messages
remain in the engine Console/log during Play.

The language server has no npm dependencies, bounds protocol/output buffers,
cancels obsolete jobs and times out native checks. Use trusted project source and
review configured executable paths. Compilation is not a secure hostile-code sandbox.

See the [extension README](../extensions/zed-legacyengine-angelscript/README.md),
[VS Code support](vscode.md), [Learn AngelScript](learn-angelscript.md) and
[API reference](scripting-reference.md).
