# Automation and limitations

The [Release workflow](../.github/workflows/release.yml) builds the engine/player,
packages Linux and Windows distributions and publishes the offline HTML manual.
Tagged releases include engine archives, documentation and checksums. The release workflow also packages the AngelScript VS Code extension as a VSIX
artifact and tagged-release asset. It also builds the Zed WASM adapter and
packages the Zed extension sources/adapter as a ZIP.

Project test executables and CTest integration are disabled. Existing verification
sources are retained for manual maintenance; no automated test suite is run by the
project build. See [build and manual verification](building.md).

AngelScript is an initial integration, not an automatic binding of every native
subsystem. Use [the API reference](scripting-reference.md) as the supported surface.
Full native component bindings, Inspector custom fields, hot reload, a complete semantic
language server and an interactive script debugger are not implemented.

A desktop OpenGL environment is needed for graphical checks. Native dialogs,
clipboard, system Trash, audio hardware and physical gamepads need target-platform
verification; a successful compile or headless example is not proof of those paths.

[VS Code support](vscode.md) includes an optional native compile-only checker and
a lightweight completion/navigation index, not a breakpoint debugger.
