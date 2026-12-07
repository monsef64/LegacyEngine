# Third-party licenses and notices

This directory is shipped with the engine as `data/license/`. The engine's own
license remains in the repository/package root `LICENSE`.

## Direct dependencies and assets

| Component | Source/version used by this checkout | Notice |
| --- | --- | --- |
| Luau VM/compiler (prebuilt SDK with matching headers) | pinned 97b2f4bf9cd935bed666f3e643a3b749b4d22f38, MIT + Lua notices | Luau.txt, Luau-Lua.txt |
| LZ4 | vendored v1.10.0, BSD-2-Clause | lz4.txt |
| Monocypher | 4.0.2, used under BSD-2-Clause | Monocypher.txt |
| SDL | release-3.4.20 (CMake default) | SDL3.txt |
| Jolt Physics | v5.3.0 | Jolt.txt |
| raylib rmodels / raymath / private raylib types | pinned 448c1fd20556dab41dd9f27252d56763065a6f27, zlib/libpng; altered CPU-only source | raylib-models/*.txt |
| tinyobj_loader_c / cgltf / Model3D / vox_loader / stb_image_write | pinned raylib rmodels parser headers; see third_party/raylib_models/UPSTREAM.md | model-loaders/*.txt |
| zlib | v1.3.1 standalone; portable public-header fallback in third_party/zlib-headers | zlib.txt |
| meshoptimizer | v0.22 | meshoptimizer.txt |
| Recast Navigation / Detour | v1.6.0 | RecastNavigation.txt |
| Dear ImGui | v1.92.5-docking | DearImGui.txt |
| ImGuizmo | 105e4fde45e4e74aae8973d98750820ef7aca7e2 | ImGuizmo.txt |
| glad and generated OpenGL/Khronos headers | glad 2.0.8 | glad.txt, Khronos.txt, Apache-2.0.txt |
| miniaudio | vendored `third_party/miniaudio` | miniaudio.txt |
| simdjson | vendored 3.12.3 | simdjson.txt |
| nlohmann/json | vendored `third_party/json` | nlohmann-json.txt |
| stb_image | vendored `third_party/stb` | stb.txt |
| Roboto Mono coding font | vendored `third_party/robotomono`, OFL-1.1 | RobotoMono.txt |
| ImGuiColorTextEdit | pinned in `third_party/texteditor/UPSTREAM`, MIT | ImGuiColorTextEdit.txt |
| Roboto font | vendored `third_party/roboto` | Roboto.txt |
| Font Awesome Free | vendored `third_party/fontawesome` | FontAwesome.txt |

`sdl3-bundled/` contains SDL's bundled HIDAPI alternative-license notices and
yuv2rgb license. HIDAPI offers a choice of licenses; including its GPL alternative
text does not mean that alternative has been selected for the engine.

The upstream notice texts are preserved. A few source-embedded license comments
(Khronos and the format-loader headers) are extracted
without rewriting their terms. Apache-2.0.txt provides the full Apache license text
also referenced by glad.

## Refreshing

After configuring CMake so the pinned dependencies exist under `<build>/_deps`, run:

```sh
python3 tools/collect_licenses.py <build>
```

Release packaging runs this command before copying `data/`. If dependencies or
vendored assets change, review this index and any new embedded notices as well.
A build using a system-provided SDL may need the corresponding distributor's
additional notices; the checked-in SDL notice matches the default vendored build.
