# Build and manual verification
Requires a C++17 compiler, CMake 3.20+, Git and platform development libraries.
Supported desktop platforms are Linux and Windows; macOS builds are not supported,
and CMake rejects Darwin targets.
CMake fetches SDL3 (if not installed), Jolt, Dear ImGui, ImGuizmo, and the pinned
MyGUI 3.5.5 frontend with pugixml/UTF8-CPP. MyGUI's upstream build requires CMake
3.22, so this project compiles its pinned upstream source lists directly to retain
the engine's CMake 3.20 minimum. Luau uses [pinned precompiled SDKs](luau-prebuilt.md)
for the supported Linux/MinGW-w64 x64 platforms; normal engine builds do not clone
or compile upstream Luau.
Use the SDK's GCC major or newer on Linux (exact major on MinGW), or provide a compatible prebuilt
`LEGACY_LUAU_ROOT` for an offline/custom toolchain.
GLAD, Roboto/Font Awesome fonts, miniaudio, simdjson, nlohmann/json and stb_image
are included under `third_party/`.

On Debian/Ubuntu, install the window/audio/OpenGL development dependencies used
in [Linux Build](../.github/workflows/linux.yml). Then:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target LegacyEngine LegacyPlayer --parallel 2
./build/LegacyEngine
```

Convenience wrappers for these commands live in `scripts/`:
`scripts/build-engine.sh` builds the ImGui editor/player and
`scripts/build-qt-editor.sh` builds the native Qt editor. Both default to
source dependencies and accept `--prebuilt`, `--jobs`, `--clean` and `--run`;
see [`scripts/README.md`](../scripts/README.md). The alternate MyGUI launcher/editor
can be selected with `./build/LegacyEngine --mygui`; its smoke path is
`./build/LegacyEngine --mygui --smoke-test`. The default launch remains the existing
ImGui editor.

Use `-DLEGACY_VENDORED_SDL=ON` to force a static vendored SDL build.
A graphical session and an OpenGL 3.3-capable driver are required at runtime.
File and folder selection defaults to Zenity on Linux (`zenity` must be installed)
and the OS-native dialog on Windows. **Editor Settings > File picker** can
switch to the built-in ImGui picker. If the native backend is unavailable, the
request falls back to ImGui with an explanation; no portal is required.
Linux CI builds on Ubuntu 24.04; check its run log for the resulting glibc requirement.
Test compilation and CTest integration have been removed from the project.
No test executables are generated, even when an old build cache has
`BUILD_TESTING=ON`; configuration forces it off before loading dependencies.
Historical test sources remain in `tests/` for reference, and manual verification
checklists remain in `docs/manual/`. Reconfigure an existing build directory to
remove stale test targets; previously built test binaries may remain on disk but
are no longer built or registered by this project.

For headless graphical checks on Linux:

```sh
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a build/LegacyEngine --smoke-test
```

Smoke tests finish after 120 rendered frames. Screenshot capture is no longer
part of the editor or Actions artifacts.

Engine GLSL sources live in `data/shaders/` (lit, unlit/shadow, and skybox vertex
and fragment files). CMake copies `data/` beside the executable, and release
archives include it. Keep that directory beside the engine when moving binaries;
shader files are loaded from the executable's directory, not the working directory.
Missing shader data is reported as an initialization/render error. Edit these
files and rebuild to refresh the runtime copy; no C++ shader strings are maintained.
The alternate MyGUI frontend also loads the packaged `data/mygui/` skin, pointer,
font atlas and OpenGL shaders. Keep the full `data/` directory with the executable.

## Offline scripting reference

Every Linux and Windows engine archive (including the experimental Windows 7
build) includes the complete offline HTML manual beside the executables:
`docs/index.html` and
`docs/scripting-reference.html`. Open **Help > Documentation** or
**Help > Scripting Reference** in the engine; both work offline and locate the
manual beside the executable, even after opening a project elsewhere.

## Compact release binaries

`LEGACY_SMALL_RELEASE=ON` (the default) enables function/data sections and linker
section garbage collection for optimized GNU/Clang builds on Linux and Windows
MinGW-w64. This discards unreachable compiled code, including unused routines
inside static-library objects; it does not disable engine subsystems, remove
supported asset formats, change optimization level, or remove runtime data.
Debug builds are unaffected. Set `-DLEGACY_SMALL_RELEASE=OFF` to compare builds.

The Windows and Linux packaging workflows strip unneeded symbols **only from
the packaged executable copy**. The build-directory executable retains its
symbols. Keep all bundled runtime DLLs, shaders, particle data, documentation and
licenses; they are not expendable size savings. No executable packer is used.

A Linux Release/headless-SDL build measured during implementation:

| Executable | Bytes |
| --- | ---: |
| Previous linking settings, unstripped | 15,796,656 |
| Section garbage collection, unstripped | 13,740,696 |
| Section garbage collection, packaged/stripped copy | 12,194,640 |

The combined reduction is about 22.8%. These are executable sizes, **not archive
or full installation sizes**; Windows builds and other toolchains will differ.
The full desktop runtime and Windows MinGW package need manual verification.

## Engine versions and GitHub releases

`VERSION` contains the local development baseline (`MAJOR.MINOR.PATCH`), initially
`0.1.0`. A normal CMake build displays `<VERSION>-dev` in **Help > About**.
CI development builds append the short commit ID. To set a version explicitly:

```sh
cmake -S . -B build -DLEGACY_ENGINE_VERSION=1.2.3
```

This is a CMake cache setting: reconfigure with a new value when reusing a build
directory. The generated `engine_version.hpp` supplies the About window; do not
edit a second hard-coded UI version. Update `VERSION` in a normal change when
advancing the development baseline. Release tags override this baseline; a
release does not automatically modify or commit `VERSION`.

### Automatic releases after all packages succeed

After these workflow changes land on `main`, eligible pushes to `main` automatically
build all packages and publish a development **prerelease** named
`v<VERSION>-dev.<12-character-commit>`. Feature branches and PRs only produce
Actions artifacts. Development prereleases do not replace the latest stable release.
The Release workflow calls the separate **Windows Build**, **Linux Build**,
**VSC Extension** and **Zed Extension** workflows, waiting for both Windows
MinGW-w64 variants and Linux, each including offline documentation. A failed/cancelled build prevents publication.
A draft release is used during upload and is published only once all assets are attached.

The complete release includes:

- Linux x86_64 `.tar.gz`;
- Windows x64 `.zip`;
- experimental Windows 7 SP1 x64 `.zip`;
- offline documentation `.zip`;
- `SHA256SUMS.txt` for the downloadable files.

Push a SemVer tag such as `v1.2.3` for a stable release, or `v1.3.0-rc.1` for an RC
prerelease. These also wait for every package, rather than publishing Linux first.

### Publish from Actions

You can still choose a version manually:

1. Open **Actions > Release > Run workflow**.
2. Choose the branch/commit to build and enter **version**, such as `1.2.3` or
   `1.3.0-rc.1` (a leading `v` is optional).
3. Keep **Publish GitHub Release** checked and run the workflow. It validates the version, builds the selected commit, then
   creates `v1.2.3` and a GitHub Release with generated notes. The engine archive
   is named `LegacyEngine-1.2.3-linux-x86_64.tar.gz` and its About window shows
   `1.2.3`. Both Windows archives, documentation and checksums
   are attached to that same release.

The result appears at [GitHub Releases](https://github.com/monsef64/LegacyEngine/releases),
not just in Actions artifacts. The run summary contains a direct release link.

For artifacts only, uncheck **Publish GitHub Release**; the version input is ignored
and no tag/release is created. Publishing on a branch without a version fails early
with instructions instead of silently producing artifacts.
Alternatively, pushing a tag such as `v1.2.3` triggers the same release build.
Use semantic versions: patch for fixes, minor for compatible features, major for
breaking changes. Prerelease versions such as `1.3.0-rc.1` are marked as GitHub
prereleases; build metadata (`+...`) is not supported.

Existing tags may only be reused for the same commit. Rerunning that release
replaces matching assets, so prefer a new version for changed code. Publication
requires the repository's Actions policy to allow `contents: write`; no PAT is
needed. Windows builds are called directly by the Release workflow, so manual
publishing does not rely on a newly created tag triggering another workflow.
Only the final publishing job receives `contents: write`; build jobs remain read-only.
If upload fails, a new release stays a draft; rerun failed jobs to complete it.
Rerunning an already published release replaces its assets in place.

### Manual verification

- Merge an eligible change to `main`; verify a development prerelease appears only after all package jobs succeed.
- Verify a failed Windows/Linux job leaves no newly published release.
- Configure/build locally and open About; check `<VERSION>-dev`.
- Reconfigure with `-DLEGACY_ENGINE_VERSION=1.2.3-rc.1`; rebuild and check About.
- Dispatch with **Publish GitHub Release** unchecked; confirm development artifacts and no release.
- Leave publishing checked without a version on a branch; confirm an actionable validation error.
- On a suitable release commit, dispatch a new prerelease version and inspect
  the tag target, release notes, prerelease flag, archive name and packaged About.
- Rerun the same version at the same commit; check asset replacement. Reusing a
  version on a different commit must fail before building.

Publishing is a real remote operation; it is not performed during local validation.

## Experimental Windows 7 SP1 x64 package

The Windows workflow builds **two separate artifacts**: the normal UCRT64 package
and `Windows7-x64-experimental`, built in MSYS2 **MINGW64 (MSVCRT)**. Do not use the
UCRT64 artifact as a Windows 7 package. Build on a modern Windows host; installing
current MSYS2 on Windows 7 is not required or supported by these instructions.

In a modern MSYS2 MINGW64 shell with Git, GCC, CMake, Ninja and Python installed:

```sh
cmake -S . -B build-win7 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ \
  -DLEGACY_WINDOWS7=ON
cmake --build build-win7 --target LegacyEngine --parallel 2
```

Package `LegacyEngine.exe`, `data/`, the license and its transitive MinGW runtime
DLLs together (see the Windows workflow). Run
`python tools/audit_windows7_imports.py package/LegacyEngine` from the toolchain
shell after packaging. This gate checks PE subsystem versions, missing/unreviewed
DLLs, UCRT dependencies and a conservative list of known newer static imports.
It is **not** a complete API-availability check: dynamically loaded APIs, driver
requirements and future toolchain changes still need review and runtime testing.
Do not copy system DLLs from newer Windows installations to bypass errors.

The compatibility build targets Windows 7 SP1 **64-bit**, retains OpenGL, and
omits unused SDL Renderer/GPU/Vulkan backends. A vendor-provided **OpenGL 3.3**
driver is mandatory; the stock Windows software driver is insufficient. This
package remains experimental until verified on real Windows 7 SP1 hardware.
Windows 7 itself is out of security support.

### Lower-cost defaults

`LEGACY_WINDOWS7=ON` defaults `LEGACY_LOW_END_DEFAULTS` to ON. New/missing shadow
settings use one 512px map instead of 1024px cascaded maps, reducing shadow passes
and map storage at a quality tradeoff. Existing project settings are preserved;
change their Rendering shadow mode/resolution explicitly if needed. Normal builds
retain their existing defaults. The low-end option can also be enabled separately
on other platforms, or explicitly disabled for the compatibility build. No frame
rate improvement has been benchmarked on Windows 7 hardware.

### Manual Windows navigation and compatibility checklist

- Start both packages on their intended OS with a vendor OpenGL driver; check
  startup, project open/save, assets, sound and Play/Stop. On Windows 7, verify
  there is no missing-DLL/entry-point error before calling the package usable.
- Hover Scene, hold RMB, move the mouse, and use WASD/QE and Shift. Repeat after
  editing an Inspector text field and while hovering (not dragging) a gizmo.
- Release RMB, press Escape, or Alt-Tab: cursor/grab must be restored. Return and
  repeat. Check MMB pan, Alt+MMB orbit, wheel zoom and Game input separately.
- Try remote desktop/relative-input failure if available: navigation should use
  the confined-warp fallback and log a warning rather than silently refuse RMB.
- Compare a fresh project against an existing project: low-end defaults should
  affect only missing settings, and saved rendering settings must survive reload.

## Windows console and Assets panel performance

Windows builds use the GUI subsystem and do not open a command window on normal
launch. To enable a debug console, run `LegacyEngine.exe -debug` (or add `-debug`
to a shortcut's target). It attaches to the launching console when possible,
otherwise opens one; engine logs go there. This also applies to the experimental
Windows 7 package. Linux terminal behavior is unchanged.

The Assets panel caches directory listings and file/directory metadata instead
of canonicalizing/stat-ing paths on every frame and sort comparison. Folder,
project, search-scope and asset-revision changes refresh the snapshot; external
filesystem edits are picked up within roughly one second while the panel is
visible. New folders/scripts/materials/cubemaps invalidate the listing directly.
Path containment validation remains in place when collecting entries and when
performing file operations.

Manual verification (no automated tests required):
- With the same scene, compare Profiler > Editor / panels / assets with Assets
  visible and with Console visible; compare warmed-up averages, not startup or
  thumbnail generation. Repeat in grid/list mode and with a large folder/search.
- Create/import/rename/copy/move/delete/undo assets; navigate folders, expand
  multi-mesh models, change projects, and verify the listing and thumbnails.
- Add/remove/change files externally and wait a second with Assets visible.
- On Windows, double-click the executable: no console should flash or remain.
  Repeat with a shortcut containing `-debug` and from a command prompt; logs
  should appear in the allocated/attached console. Repeat on Windows 7 if used.

Windows runtime behavior and FPS improvements require manual desktop validation;
no specific FPS gain is promised by the filesystem cache.

Mesh LOD authoring and conservative static-occlusion baking are described in
[Mesh LOD and baked occlusion](lod-and-occlusion.md). The build fetches
meshoptimizer v0.22 for opt-in simplification; its MIT notice is packaged under
`data/license/meshoptimizer.txt`.

[Terrain chunks and Navigation](navigation.md) documents smaller camera-culled
terrain pieces, the Recast/Detour bake window and scriptable Navmesh Agents.

## Lean Jolt build

The static Jolt build excludes its debug renderer, built-in profiler, ObjectStream
serialization/attribute metadata and C++ RTTI. LegacyEngine uses its own collider
wireframes, frame profiler and JSON scene serialization; those remain available.
Jolt's internal type registration and supported collision shapes remain intact.
This is upstream feature configuration, not a maintained fork of Jolt.

Optimized GNU/Clang builds keep function/data sections and linker garbage
collection (`LEGACY_SMALL_RELEASE=ON`). `LEGACY_PHYSICS_LTO=ON` additionally enables
supported IPO for Jolt in Release/MinSizeRel only. The rest of the editor does not
use whole-program LTO, limiting compiler/linker memory requirements. Unsupported
IPO toolchains fall back to the section-GC build; set
`-DLEGACY_PHYSICS_LTO=OFF` to diagnose toolchain/linker issues. Use `-j1` on
memory-limited systems. Windows builds continue to use MinGW-w64, not MSVC.

Measure the **stripped executable**, not `libJolt.a`: LTO archives contain compiler
IR and can grow even when the final executable shrinks. Release packaging already
strips unneeded symbols. Keep the same compiler, configuration and strip options
when comparing sizes; compressed archive size and Windows results will differ.

### Native Linux release packages

Linux CI produces Debian (`.deb`), RPM (`.rpm`) and Arch/pacman
(`.pkg.tar.zst`) packages in addition to the portable tarball. The release
coordinator requires all three and publishes them with `SHA256SUMS.txt`.
These are x86_64 binaries built on Ubuntu 24.04, requiring glibc 2.39 or newer
and an OpenGL-capable desktop/driver; packaging does not make the binaries
compatible with older distributions.

Install the matching release asset with your distribution's package manager:

```sh
sudo apt install ./LegacyEngine-VERSION-linux-x86_64.deb
sudo dnf install ./LegacyEngine-VERSION-linux-x86_64.rpm
sudo pacman -U ./LegacyEngine-VERSION-linux-x86_64.pkg.tar.zst
```

Packages preserve the portable layout under `/opt/legacyengine`, including data,
licenses and offline documentation, and provide `legacyengine`, `legacyplayer`
and `legacyscriptcheck` commands plus an editor desktop entry. Keep projects in
your own writable directory, not the system-owned installation directory.
Packages are unsigned standalone release assets, not distribution repositories;
verify their release checksums before installing.

CI uses pinned FPM 1.16.0 to package the already staged portable directory through
`tools/package_linux.sh`. Native package versions map SemVer prereleases to
manager-specific spellings; filenames retain the original release version.


## Model loader dependencies

Source models use standalone OBJ, FBX (ufbx), M3D and VOX decoders. Assimp and
glTF/GLB source import are not enabled. Source builds fetch standalone zlib for
engine documents. Prebuilt SDK production/download uses
`dependencies-mygui-v2`; this frontend's binary SDK must be published by the
Dependency libraries workflow before `PRECOMPILED_LIBS=ON` can use it. Clear stale
SDK path/URL/hash overrides when switching dependency sets.
Geometry residency is demand-driven, not proactively loaded for every scene model.
See [model formats and boundaries](models.md#format-specific-loaders-assimp-replacement).
No builds or tests were run for this migration.
