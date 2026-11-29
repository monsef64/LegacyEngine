# Automation and limitations

## Build workflows

| Actions workflow | Definition | Output |
| --- | --- | --- |
| **Windows Build** | [windows.yml](../.github/workflows/windows.yml) | MinGW-w64 UCRT64 and experimental Windows 7 MSVCRT ZIPs, including the native script checker |
| **Linux Build** | [linux.yml](../.github/workflows/linux.yml) | Linux archive including editor/player/checker and offline HTML documentation |
| **VSC Extension** | [vscode.yml](../.github/workflows/vscode.yml) | Installable AngelScript VSIX |
| **Zed Extension** | [zed.yml](../.github/workflows/zed.yml) | ZIP with extension sources and compiled WASM adapter |

Each workflow supports pull requests, feature-branch pushes and **Run workflow**.
They are also reusable through `workflow_call`. Standalone runs build/download
artifacts only; they do not publish releases.

The [Release coordinator](../.github/workflows/release.yml) calls all four workflows
for `main` pushes, `v*` tags and manual runs. Those pushes do not also start duplicate
standalone builds. All artifacts are collected from the same coordinator run.
Publication waits for every build and version validation to succeed, then includes
engine archives, documentation, both editor extensions and checksums. Main pushes
publish development prereleases; manual publication can be disabled for build-only runs.

Project test executables and CTest integration are disabled. Existing verification
sources are retained for manual maintenance; no automated test suite is run by the
project build. See [build and manual verification](building.md).

AngelScript is an initial integration, not an automatic binding of every native
subsystem. Use [the API reference](scripting-reference.md) as the supported surface.
All 33 Inspector component types have typed existing-component access and a reviewed
field/command subset in the [component API](components-scripting.md). Deep asset-array
editing, custom Inspector fields, hot reload, a full semantic language server and an
interactive script debugger are not implemented.

A desktop OpenGL environment is needed for graphical checks. Native dialogs,
clipboard, system Trash, audio hardware and physical gamepads need target-platform
verification; a successful compile or headless example is not proof of those paths.

[VS Code support](vscode.md) includes an optional native compile-only checker and
a lightweight completion/navigation index, not a breakpoint debugger.
