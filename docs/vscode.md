# VS Code and LuaJIT

Use VS Code's Lua support or a Lua language-server extension configured for
**LuaJIT**, not Luau. The engine's external-editor option still opens script files.
New engine scripts use `.lua`; `.ls` and legacy `.luau` paths are accepted by the
engine but may require a manual Lua language association in the external editor.

The previous `legacyengine-luau` companion and its Luau-LSP declaration generator
have been removed. Remove its `luau-lsp.types.definitionFiles` settings and disable
that companion in existing workspaces. Generated `.legacyengine/luau` declarations
are obsolete and are not required by the engine.

The integrated script editor continues to provide engine API/member completion,
syntax diagnostics and Inspector discovery without running source. A replacement
Lua language-server engine-definition package is not included in this migration.
See [LuaJIT integration](luajit.md) and [scripting](scripting.md).
