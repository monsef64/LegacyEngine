> **AngelScript:** scripts use `.as` files. Start with [Learn AngelScript](docs/learn-angelscript.md)
> and the [API reference](docs/scripting-reference.md). Back up older projects before resaving.

# LegacyEngine

A C++17 3D editor built with SDL3, OpenGL, Dear ImGui, Jolt and miniaudio.

![LegacyEngine editor](docs/screenshot.png)

## Highlights

- Dockable Scene/Game views, Hierarchy, Inspector, Asset Browser and read-only diagnostic console.
- GameObjects, physics, cameras, audio, dynamic lights and filtered shadows.
- Project-owned materials, textures, six-face/HDR skyboxes and JSON projects.
- Embedded AngelScript: per-object scripts, lifecycle, transforms and named input.
- Play/Pause/Stop, undo/redo, ImGui project dialogs and keyboard/mouse/gamepad input.

## Build

Requires a C++17 compiler, CMake 3.20+, Git and desktop/OpenGL development libraries.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
./build/LegacyEngine
```

A graphical session and OpenGL 3.3 driver are required. See the
[build guide](docs/building.md) for dependencies and manual verification.

## Documentation and downloads

Read the **[documentation](docs/index.md)** for editor guides, component settings,
native gameplay components and limitations. Detailed usage lives there rather
than in this README.

Separate Actions workflows build [Windows](.github/workflows/windows.yml),
[Linux](.github/workflows/linux.yml), the [VS Code extension](.github/workflows/vscode.yml)
and the [Zed extension](.github/workflows/zed.yml). Each supports manual artifact builds.
The [Release coordinator](.github/workflows/release.yml) gathers all four outputs,
offline documentation and checksums before publishing a complete release.
Extract the **legacyengine-docs** artifact and open `index.html` offline; Linux
packages include the HTML docs as well. See
[versioning and publishing](docs/building.md#engine-versions-and-github-releases).
See [documentation build instructions](docs/index.md#build-this-documentation)
for offline use.

### Levels and rendering settings

Create and switch project-owned levels through **Project > Levels**.
Toggle VSync in **Project > Project Settings > Rendering**. Engine GLSL lives in
`data/shaders/`; keep the packaged `data/` directory beside the executable.

Model source imports support OBJ, glTF/GLB, and Half-Life 1 GoldSrc MDL (IDST v10), including skeletal animations.
See [Jolt migration and manual checks](docs/manual/jolt-and-model-imports.md) for physics details.

## License

**GNU General Public License, version 2 only** (`GPL-2.0-only`). See [LICENSE](LICENSE).
Third-party dependencies and assets retain their respective licenses and notices,
collected under [`data/license/`](data/license/README.md) and included in releases.
