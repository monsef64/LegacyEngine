# Precompiled dependency libraries

Use the exact CMake switch `-DPRECOMPILED_LIBS=True` (`-PRECOMPILED_LIBS`
is not valid CMake command-line syntax).

```sh
cmake -S . -B build-binary -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=True -DPRECOMPILED_LIBS_ROOT="$HOME/LegacyDependencies"
cmake --build build-binary --parallel 2
./build-binary/LegacyEngine
```

**Availability:** this repository does not yet publish a full dependency SDK.
The existing Luau-only SDK and engine release archives are NOT full SDKs. Until
matching SDKs are distributed, a binary provider must supply the layout below.
Turning the flag on alone reports this requirement rather than secretly cloning
and compiling dependencies. Normal source mode remains the default.

A trusted SDK archive can also be retrieved with an integrity check:

```sh
cmake -S . -B build-binary -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=True \
  -DPRECOMPILED_LIBS_URL="https://your-host/your-sdk.tar.gz" \
  -DPRECOMPILED_LIBS_SHA256="<64 hexadecimal digits from your SDK publisher>"
```

Use a new build directory when changing source/binary modes. Downloading and
extracting the SDK is the only FetchContent operation in binary mode. With a
local SDK there are no dependency downloads. Engine libraries and bundled small
sources (GLAD, miniaudio, simdjson, text editor, Monocypher) still compile; this
switch skips fetched dependencies, not compilation of the engine itself.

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

Only single-config Release GCC/MinGW SDKs are currently accepted. Compiler major,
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
| Jolt | 5.3.0, same flags/public compile definitions as CMakeLists.txt |
| assimp::assimp | 5.4.3; OBJ/glTF/MDL plus MD2 support |
| zlibstatic | Assimp's zlib, including generated zconf.h |
| libzstd_static | 1.5.7 |
| legacy_imgui_core | ImGui 1.92.5-docking core + imgui_impl_sdl3.cpp |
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
ImGuizmo links against the core, not the engine's UI wrapper. Zlib/zstd include
paths must be public on their imported targets. Luau imports are taken entirely
from this SDK in binary mode, without downloading the separate Luau package.

## Manual verification

No automated tests or test targets are added. Configuration should reject a
missing SDK, invalid hash, incompatible metadata, missing target or non-imported
target before dependency source configuration. A matching SDK still requires a
real editor/player link and desktop launch on each supported platform; metadata
validation is not an ABI compatibility proof. No full SDK link/desktop run has
yet been verified for this mode.

Configuration-only manual checks completed in this checkout: no-SDK error and
missing-target error were confirmed; a deliberately synthetic SDK containing
imported interface placeholders configured/generated the full engine graph without
fetching dependencies. That placeholder probe was not built or linked and is not
a usable binary SDK. The original source-mode dependency versions are unchanged.
