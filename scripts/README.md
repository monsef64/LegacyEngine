# Build scripts

Convenience wrappers around the CMake commands documented in
[`docs/building.md`](../docs/building.md). Run them from any directory; they
resolve the repository root themselves.

| Script | Target | Default dependency mode |
| --- | --- | --- |
| `scripts/build-engine.sh` | `LegacyEngine` (ImGui editor) and `LegacyPlayer` | source |
| `scripts/build-qt-editor.sh` | `LegacyEngineQt` (native Qt editor) | source |

Both scripts accept:

```sh
--source        # build SDL3, Jolt, ImGui, ... from source (default)
--prebuilt      # use the published binary dependency SDK (GCC 13+)
--jobs N        # parallel jobs (default: all cores)
--build-dir DIR # build directory (default: build / build-qt)
--clean         # remove the build directory first
--run           # launch the built executable
```

Examples:

```sh
scripts/build-engine.sh --prebuilt --run
scripts/build-qt-editor.sh --prebuilt --jobs 4
scripts/build-engine.sh --clean --build-dir build-source
```

## Requirements

- CMake 3.20+, Git, Python 3 and a C++17 compiler.
- The Luau SDK is prebuilt even in source mode; Linux needs GCC 13 or newer.
- Linux window/audio/OpenGL development packages (X11, Wayland, ALSA,
  PulseAudio/PipeWire, Mesa). See the package list in
  [`.github/workflows/linux.yml`](../.github/workflows/linux.yml) and
  [`.github/workflows/linux-qt.yml`](../.github/workflows/linux-qt.yml).
- The Qt editor additionally needs Qt 6.4+ Widgets, OpenGL and OpenGLWidgets
  development packages (for example `qt6-base-dev libqt6opengl6-dev`).

## Windows

Use CMake directly on Windows; see `docs/building.md` for the MinGW-w64
workflow. The shell scripts above target Linux (and macOS with the equivalent
development packages).
