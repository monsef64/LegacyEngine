> **Model-loader scope:** the engine uses vendored tinyobj_loader_c, ufbx, m3d.h
> and vox_loader; it does not require or link Assimp. The selected
> `dependencies-model-loaders-v2` SDK includes standalone zlib 1.3.1, RmlUi 6.2,
> and static FreeType. Older releases may contain unused Assimp archives.
> Producer checks validate dependency linkage, not runtime model-decoder behavior.

# Precompiled dependency libraries

Use the exact CMake switch `-DPRECOMPILED_LIBS=True` (`-PRECOMPILED_LIBS`
is not valid CMake command-line syntax).

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPRECOMPILED_LIBS=True
cmake --build build --parallel 2
./build/LegacyEngine
```

No SDK path is required. CMake selects Linux x86_64 GCC, Windows MSYS2 UCRT64,
or Windows MSYS2 MINGW64/MSVCRT and downloads the published
`dependencies-model-loaders-v2` archive. SHA256 is checked before extraction.
Checked-in digests take precedence; when the package manifest has no digest,
checksums are retrieved from the same publisher's immutable HTTPS release asset.
Missing/incomplete publications fail clearly; they never fall back to
cloning/building dependencies. Use a new build directory when switching
source/binary modes, or remove the old CMake cache.

**Previous release (incompatible with the memory fork):** [dependency SDK v3](https://github.com/monsef64/LegacyEngine/releases/tag/dependencies-v3).
All three producer jobs and relocated editor/player link checks passed in
[GitHub Actions](https://github.com/monsef64/LegacyEngine/actions/runs/47351368838).
Downloads are about 14 MB per platform. Release archive SHA256 digests are pinned
in `cmake/dependency-packages-v4.json` after v4 publication. The older v3 digest manifest is retained for reference.

Source mode remains the default. Only fetched libraries are precompiled; engine
code and bundled small sources (GLAD, miniaudio, simdjson, text editor, Monocypher)
still compile. The SDK includes Luau built with the same compiler as its other
libraries, rather than requiring a separately supplied Luau path.

Optional offline/custom overrides are still supported:

```sh
cmake -S . -B build-binary -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=True -DPRECOMPILED_LIBS_ROOT="$HOME/LegacyDependencies"
```

A custom archive can be specified with `PRECOMPILED_LIBS_URL` and its mandatory
`PRECOMPILED_LIBS_SHA256`. These are advanced overrides, not required for normal use.

## Building and publishing packages

`.github/workflows/dependency-libraries.yml` builds Linux and both Windows CRT
variants. `tools/build_dependencies.sh` first builds pinned Luau, then configures
the same dependency versions/options as the engine with physics IPO disabled.
`legacy_dependency_binaries` builds only the exported external library graph.
`tools/package_dependencies.py` packages matching headers, generated headers,
archives and licenses, relocates the exported CMake targets, and bundles Luau.
Producer source/build trees are then hidden and a clean consumer must link both
LegacyEngine and LegacyPlayer against the relocated SDK before upload. This
producer check validates packaging and linkage, not runtime model-decoder behavior.

After all platforms succeed, the workflow prepares platform archives and
SHA256SUMS.txt. The published `dependencies-model-loaders-v2` release is
immutable; the publisher leaves an existing tag untouched. Dependency/ABI
changes require bumping the SDK tag in both `cmake/PrecompiledLibraries.cmake`
and `.github/workflows/dependency-libraries.yml`, then rebuilding all platforms.

## SDK provider contract, format 1

The extracted root contains:

- `LegacyDependenciesVersion.cmake`: ABI metadata shown below.
- `LegacyDependenciesConfig.cmake`: defines the imported targets below.
- Public/generated headers, binary libraries, transitive dependencies, licenses.

The SDK is executable CMake input: only use trusted publishers. Make the config
relocatable using `CMAKE_CURRENT_LIST_DIR`; do not embed a producer's home/build
paths. All target include directories and compile definitions must match the
actual binaries. Static libraries must propagate their transitive links in
`INTERFACE_LINK_LIBRARIES`, including system libraries. An SDK should bundle SDL's
installed CMake package so its platform-specific dependencies are preserved.

Example version metadata for Linux x86_64 GCC 13 (change to actual build values):

```cmake
set(LEGACY_SDK_FORMAT 1)
set(LEGACY_SDK_SYSTEM Linux)
set(LEGACY_SDK_PROCESSOR x86_64)
set(LEGACY_SDK_POINTER_SIZE 8)
set(LEGACY_SDK_COMPILER GNU)
set(LEGACY_SDK_COMPILER_MAJOR 13)
set(LEGACY_SDK_WINDOWS7 OFF)
```

Only single-config Release GCC/MinGW SDKs are currently accepted. Compiler major (or newer GCC on Linux),
architecture, platform, pointer width and Windows 7 mode must match. These checks
are necessary, not sufficient: the provider must also match libstdc++ ABI, glibc
baseline, Windows runtime (MSVCRT vs UCRT), CPU baseline and C++ compilation options.
Do not ship GCC LTO archives across incompatible compilers; build SDKs without IPO
or use exactly matching toolchains. Debug and multi-config SDKs are not supported.

Required imported target names:

| Target | Content/version matching normal source mode |
| --- | --- |
| meshoptimizer | 0.22 |
| Recast, Detour | RecastNavigation 1.6.0 |
| SDL3::SDL3 | SDL 3.4.20, matching platform dependencies |
| Jolt | 5.3.0 + `patches/jolt/0001-update-admission.patch`, memory revision 2, C++ exceptions enabled; same flags/public compile definitions as CMakeLists.txt |
| zlibstatic | Standalone zlib 1.3.1 |
| libzstd_static | 1.5.7 |
| legacy_imgui_core | ImGui 1.92.5-docking core + imgui_impl_sdl3.cpp |
| Core (`RmlUi::Core` alias) | RmlUi 6.2 Core, static |
| freetype | FreeType 2.13.3, static, optional codecs disabled |
| legacy_rmlui_platform | RmlUi 6.2 SDL3 and patched GL3 backends |
| imguizmo | 105e4fde45e4e74aae8973d98750820ef7aca7e2 |
| Luau.VM, Luau.Compiler, Luau.Ast, Luau.Common | 97b2f4bf9cd935bed666f3e643a3b749b4d22f38 |

Include any additional transitive targets (for example Luau.Bytecode). Each target
must be IMPORTED, including aliases' underlying targets. Binary targets need an
existing `IMPORTED_LOCATION_RELEASE` or `IMPORTED_LOCATION`. INTERFACE imported
wrappers are allowed. Do not call FetchContent/add_subdirectory to compile sources
inside the SDK config. No missing-target source fallback is performed.

A small illustrative fragment of the SDK config (not a complete SDK):

```cmake
set(_root "${CMAKE_CURRENT_LIST_DIR}")
add_library(meshoptimizer STATIC IMPORTED GLOBAL)
set_target_properties(meshoptimizer PROPERTIES
  IMPORTED_LOCATION "${_root}/lib/libmeshoptimizer.a"
  INTERFACE_INCLUDE_DIRECTORIES "${_root}/include/meshoptimizer")
# Define all the other targets with equivalent matching include/link metadata.
```

The engine's custom OpenGL ImGui backend remains engine source, separate from
`legacy_imgui_core`; do not include `src/ui/imgui_opengl3.cpp` in the SDK archive.
The RmlUi SDL3/GL3 platform adapters are exported as `legacy_rmlui_platform`,
while the Gameplay UI runtime wrapper remains engine source. ImGuizmo links
against the ImGui core, not the engine's UI wrapper. Zlib/zstd include paths
must be public on their imported targets. Published SDKs import their bundled
Luau, without downloading the separate Luau package.
Custom SDKs may omit Luau to use the existing separate pinned Luau downloader.

## Manual verification

Configuration rejects an unavailable release, invalid hash, incompatible
metadata, missing target or non-imported target before dependency source
configuration. A matching SDK still requires a real editor/player link and
desktop launch on each supported platform; metadata validation is not an ABI
compatibility proof. The optional `legacy_validate_gameplay_ui_gl` target checks
RmlUi rendering into a non-default framebuffer and requires a usable OpenGL
context. It is deliberately excluded from the CPU validation aggregate. The v2
SDK producer workflow must verify editor/player links on all supported platforms
before publication; desktop application launches remain unverified.

Configuration-only manual checks completed in this checkout: no-SDK error and
missing-target error were confirmed; a deliberately synthetic SDK containing
imported interface placeholders configured/generated the full engine graph without
fetching dependencies. That placeholder probe was not built or linked and is not
a usable binary SDK. The original source-mode dependency versions are unchanged.

The sandbox's outbound network restriction prevented a local direct release-asset
download (TLS EOF following GitHub's asset redirect). The dedicated Dependency
download verification workflow checks the exact one-flag command from unrestricted
GitHub runners instead. This network restriction is not a fallback to source builds.

The exact one-flag download/configure command subsequently passed on Linux,
MSYS2 UCRT64 and MSYS2 MINGW64 in
https://github.com/monsef64/LegacyEngine/actions/runs/46983057458 . No local SDK
path or custom download URL was supplied. This confirms public asset retrieval,
pinned checksum verification, extraction and imported-target configuration on all
three platforms, in addition to the producer's relocated editor/player links.

### v1 zlib header include fix

Assimp's zlib archive did not export its public/generated header include paths.
Hosts with system zlib development headers masked this omission during the original
link checks. The consumer now adds the bundled v1 SDK's `assimp-src/contrib/zlib`
and `assimp-build/contrib/zlib` paths to the imported zlib target, validating that
both zlib.h and generated zconf.h exist. No SDK redownload or system zlib-dev package
is needed. The public download workflow additionally builds legacy_json to cover
its direct consumption of those headers. Desktop launches remain unverified.


## Source-model SDK v3

The v3 packages enable OBJ, GLTF and FBX in Assimp; MDL/MD2 remain disabled.
All three platform builds and relocated editor/player links passed in workflow
run 47351368838. Original model loading, not on-disk conversion, runs inside both
editor and player. CMake downloads the checksum-pinned v3 archives automatically.
Old packages remain available but are not selected by current builds.

### Jolt memory fork compatibility

SDK metadata must declare `LEGACY_SDK_JOLT_MEMORY_REVISION=2`; upstream or old
prebuilt Jolt archives are rejected before import. Rebuild dependency SDKs from
this tree (or use `PRECOMPILED_LIBS=OFF`). The old immutable dependencies-v3
packages do not contain this fork; do not relabel them as revision 2. See
`docs/manual/physics-oom.md` for the supported runtime allocation contract.


### Missing zlib headers in an existing SDK

The consumer prefers a matching zlib.h/zconf.h pair from standalone or legacy
bundled SDK layouts, including source-local configuration headers. If neither
pair is included, it uses the vendored portable zlib 1.3.1 public headers while
continuing to link the SDK's prebuilt zlibstatic archive. No library is compiled
and no system zlib header is selected implicitly. This fallback covers the stable,
unprefixed public zlib 1.x API used by the engine; custom ABI/prefixed SDKs must
supply their own matching headers. Re-run the same configure/build command after
updating the source checkout; deleting the downloaded SDK is not required.
