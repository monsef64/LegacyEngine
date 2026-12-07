# Zed and LuaJIT

The script editor is the default. Select Zed in the engine's external
script-editor preference to open assets externally. Ensure the editor's command
is installed and available on PATH.

Use Lua language support configured for LuaJIT. New assets use `.lua`; legacy
`.luau` and `.ls` paths may need a manual Lua file association. The engine API
catalog is `data/lua-api.json`; it is not a language-server definition package.
Source uses Lua 5.1 syntax. See [migration notes](luajit.md).

The engine does not currently ship a dedicated Zed extension package.
`LegacyScriptCheck` is a standalone compiler-only tool: it reads source from
stdin, never runs it, and emits tab-separated severity, row, column and message.
Building it: `cmake --build build --target LegacyScriptCheck`. This is not a
semantic type/API analyzer or a debugger.

See the [workflow](scripting.md) and [reference](scripting-reference.md).
