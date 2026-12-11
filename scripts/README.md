# Build scripts

Convenience wrappers around the CMake commands documented in
[`docs/building.md`](../docs/building.md). Run them from any directory; they
resolve the repository root themselves.

| Script | Targets | Default dependency mode |
| --- | --- | --- |
| `scripts/build-engine.sh` | `LegacyEngine` and `LegacyPlayer` | source |

The script accepts:

```sh
--source        # build dependencies from source (default)
--prebuilt      # use the published binary dependency SDK (GCC 13+)
--jobs N        # parallel jobs (default: all cores)
--build-dir DIR # build directory (default: build)
--clean         # remove the build directory first
--run           # launch the built editor
```

Example:

```sh
scripts/build-engine.sh --prebuilt --run
scripts/build-engine.sh --clean --build-dir build-source
```

## Requirements

- CMake 3.20+, Git, Python 3 and a C++17 compiler.
- The Luau SDK is prebuilt even in source mode; Linux needs GCC 13 or newer.
- Linux window/audio/OpenGL development packages (X11, Wayland, ALSA,
  PulseAudio/PipeWire, Mesa). See the package list in
  [`.github/workflows/linux.yml`](../.github/workflows/linux.yml).

## Windows

Use CMake directly on Windows; see `docs/building.md` for the MinGW-w64
workflow. The shell wrapper targets Linux.
