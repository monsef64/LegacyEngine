# Automation and limitations

## Dependency libraries

The separate [Luau prebuilt libraries workflow](../.github/workflows/luau-libraries.yml)
compiles/publishes static SDKs for the three supported targets. Normal engine
builds import checksum-pinned binaries, never Luau source. See
[prebuilt SDKs](luau-prebuilt.md) for platform/ABI constraints.

## Build workflows

| Actions workflow | Definition | Output |
| --- | --- | --- |
| **Windows Build** | [windows.yml](../.github/workflows/windows.yml) | MinGW-w64 UCRT64 and experimental Windows 7 MSVCRT ZIPs, including the native script checker and offline HTML documentation |
| **Linux Build** | [linux.yml](../.github/workflows/linux.yml) | Linux archive including editor/player/checker and offline HTML documentation |

Each workflow supports pull requests, feature-branch pushes and **Run workflow**.
They are also reusable through `workflow_call`. Standalone runs build/download
artifacts only; they do not publish releases.

The [Release coordinator](../.github/workflows/release.yml) calls both platform workflows
for `main` pushes, `v*` tags and manual runs. Those pushes do not also start duplicate
standalone builds. All artifacts are collected from the same coordinator run.
Publication waits for every build and version validation to succeed, then includes
engine archives, documentation and checksums. Main pushes
publish development prereleases; manual publication can be disabled for build-only runs.

Project test executables and CTest integration are disabled. Existing verification
sources are retained for manual maintenance; no automated test suite is run by the
project build. See [build and manual verification](building.md).

Luau is an initial integration, not an automatic binding of every native
subsystem. Use [the API reference](scripting-reference.md) as the supported surface.
The [component API](components-scripting.md) describes the current completion
surface. Full binding parity remains under audit. Deep asset-array editing,
hot reload, a semantic language server and an interactive debugger are not implemented.

A desktop OpenGL environment is needed for graphical checks. Native dialogs,
clipboard, system Trash, audio hardware and physical gamepads need target-platform
verification; a successful compile or headless example is not proof of those paths.

[VS Code](vscode.md) and [Zed](zed.md) are external-editor alternatives. The separate
[Luau VS Code companion workflow](../.github/workflows/luau-vscode.yml) builds
a VSIX artifact with engine definitions; it is not published on Marketplace.
