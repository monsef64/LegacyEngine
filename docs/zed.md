# Zed and Luau

The integrated editor is the default. Select Zed in the engine's external
script-editor preference to open assets externally. Ensure the editor's command
is installed and available on PATH.

Use a Luau-capable language extension or file association for `.luau`, `.lua`
and `.ls`. Engine-specific completion definitions are in `data/luau-api.json`;
external extensions need the engine definitions for native component bindings.
Source uses standard Lua/Luau assignments, without engine-specific syntax.

The engine does not currently ship a dedicated Zed extension package.
`LegacyScriptCheck` is a standalone compiler-only tool: it reads source from
stdin, never runs it, and emits tab-separated severity, row, column and message.
Building it: `cmake --build build --target LegacyScriptCheck`. This is not a
semantic type/API analyzer or a debugger.

See the [workflow](scripting.md) and [reference](scripting-reference.md).
