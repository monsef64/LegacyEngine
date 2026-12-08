> **Luau:** scripts use `.luau`, `.lua`, or `.ls` files. Start with [Luau scripting](docs/scripting.md)
> and the [API reference](docs/scripting-reference.md). Back up older projects before resaving.

# LegacyEngine

A C++17 3D editor built with SDL3, OpenGL, Dear ImGui, Jolt and miniaudio.

![LegacyEngine editor](docs/screenshot.png)

## Highlights

- Dockable Scene/Game views, Hierarchy, Inspector, Asset Browser and read-only diagnostic console.
- GameObjects, physics, cameras, audio, dynamic lights and filtered shadows.
- Project-owned materials, textures, six-face/HDR skyboxes and JSON projects.
- Embedded native Luau: per-object scripts, lifecycle, transforms and named input.
- [VS Code Luau companion](docs/vscode.md): engine definitions, typed component lookup and Inspector-field tooling.
- Play/Pause/Stop, undo/redo, ImGui project dialogs and keyboard/mouse/gamepad input.

## Build

Requires a compatible GCC/MinGW-w64 C++17 compiler, CMake 3.20+, Git and
desktop/OpenGL development libraries. Luau uses [prebuilt static SDKs](docs/luau-prebuilt.md)
with matching headers; Linux supports the SDK's GCC major or newer; MinGW requires its exact major.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
./build/LegacyEngine
```

To download ready-compiled external libraries automatically, add
`-DPRECOMPILED_LIBS=True`. GitHub Actions builds and publishes the platform SDKs;
CMake selects the matching package and verifies its SHA256. See
[precompiled libraries](docs/precompiled-libraries.md) for publication status,
supported toolchains, and optional offline overrides.


A graphical session and OpenGL 3.3 driver are required. See the
[build guide](docs/building.md) for dependencies and manual verification.

## Documentation and downloads

Read the **[documentation](docs/index.md)** for editor guides, component settings,
native gameplay components and limitations. Detailed usage lives there rather
than in this README.

Separate Actions workflows build [Windows](.github/workflows/windows.yml) and
[Linux](.github/workflows/linux.yml). The [Release coordinator](.github/workflows/release.yml)
gathers engine builds, offline documentation and checksums. The integrated script
editor is the default; Code and Zed can also open script sources.
Every Linux and Windows engine archive includes the offline HTML manual in
`docs/` beside the executables, including the experimental Windows 7 build. Open
`docs/index.html` or use the editor Help menu. A separate **legacyengine-docs**
artifact is also available. See
[versioning and publishing](docs/building.md#engine-versions-and-github-releases).
See [documentation build instructions](docs/index.md#build-this-documentation)
for offline use.

### Levels and rendering settings

Create and switch project-owned levels through **Project > Levels**.
Toggle VSync in **Project > Project Settings > Rendering**. Engine GLSL lives in
`data/shaders/`; keep the packaged `data/` directory beside the executable.

Model source imports use Assimp 5.4.3, stripped to OBJ, FBX and glTF/GLB importers with exporters/tools/tests disabled. Standalone source decoders are removed. Loaded scene geometry is uploaded to GPU buffers independently of camera visibility; animation uses GPU skinning. See [model import](docs/models.md) for boundaries and SDK requirements.
See [Jolt migration and manual checks](docs/manual/jolt-and-model-imports.md) for physics details.

## License

**GNU General Public License, version 2 only** (`GPL-2.0-only`). See [LICENSE](LICENSE).
Third-party dependencies and assets retain their respective licenses and notices,
collected under [`data/license/`](data/license/README.md) and included in releases.
