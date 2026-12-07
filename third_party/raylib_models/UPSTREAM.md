# Raylib CPU-only model import

Pinned upstream: raylib commit `448c1fd20556dab41dd9f27252d56763065a6f27`.
Source: https://github.com/raysan5/raylib/blob/448c1fd20556dab41dd9f27252d56763065a6f27/src/rmodels.c

`rmodels.upstream.c` is an exact, uncompiled upstream snapshot (SHA-256
`18658fd66c573e65617338f1e8a59cc5659bbc5d9adf973fde79084f8a439e09`). `raylib.h`,
`raymath.h` and `external/*` originate from the same commit. Retain all upstream
license notices; packaged notices are in `data/license/raylib-models` and
`data/license/model-loaders`.

## Local changes (not the upstream raylib distribution)

- `scripts/extract_raylib_models.py` extracts only model/animation loading and
  unloading functions into `rmodels_cpu.c`; drawing, mesh generation, rlgl,
  window/audio modules and GPU uploads are excluded. Regenerate with
  `python scripts/extract_raylib_models.py` after editing adaptation rules.
- `raylib.h` has a **private, incompatible-with-raylib-GPU ABI**: Mesh.indices
  is uint32, and matching glTF destination arrays/casts are widened. Do not pass
  these Models to an independently compiled raylib binary.
- VOX indices are widened too; CPU conversion uses one mesh rather than upstream
  uint16 chunks. Its default palette is initialized from the existing VOX spec
  data, and an emitted-geometry count hook prevents index/geometry overflows.
- tinyobj material IO uses confined, dependency-tracked file hooks. No process
  chdir is performed. The other format IO callbacks use the same confinement.
- Upstream load/unload routines use a thread-local C allocation ledger. C-only
  setjmp boundaries stop an allocation failure before unchecked dereferences;
  scope teardown frees partial allocations. No C++ frames are long-jumped over.
- GLTF buffers are validated before attribute copies. Unsupported source features
  are rejected explicitly. uint32 indices remain intact; sampled poses stay
  parent-local for the engine. Exact clip endpoints, full names and durations
  are retained. Cubic vector tangents are scaled by interval duration.
- M3D ASCII support is enabled; clips use local sampled poses and final endpoints.
- Image hooks decode CPU images and capture lossless PNGs, not GPU textures.
  The adapter separately releases these because UnloadModel doesn't own shared
  material textures/shaders. An allocation ledger also covers parser error paths.
- Header trailing whitespace is normalized where necessary. Altered source is
  marked; the original rmodels snapshot remains byte-for-byte unchanged.

`src/models/source_raylib.cpp` converts temporary raylib data into SourceModels
records consumed by the unchanged engine cooker. Its guards invoke UnloadModel
and UnloadModelAnimations. No old decoder fallback remains in the build.

The supported subset and compatibility differences are documented in
[`../../docs/models.md`](../../docs/models.md#raylib-source-model-backend).
No builds, tests, compilation or runtime verification were performed for this
migration; source review is not a compatibility or leak-freedom guarantee.
