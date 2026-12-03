# Importing static and animated 3D models

Use **Assets > Import > Files / Models** for **OBJ, GLB or glTF only**.
OBJ imports geometry/materials; skeletal glTF/GLB also preserve supported bones
and animation clips. Keep external glTF buffers/textures next to the source.
The importer uses the BSD-licensed Assimp dependency. Other source model formats
are not supported. Existing converted engine model assets remain usable.

## Directories and destination folders

**Import > Directory (full structure)** copies a folder and all its descendants
into the currently open Assets folder, preserving nested and empty directories.
OS file/directory drops use that same current folder, not the Assets root. Name
collisions receive numbered suffixes; existing files are never overwritten.
Symbolic links and recursive imports into the source are rejected. Limits are
10,000 files, 1 GiB total, and 256 MiB per file. Copy failures remove the incomplete
new destination. Source files/directories are never modified.

Directory imports also convert recognized model sources after copying. Original
models, textures and dependencies remain in the copied structure. Failed model
conversions are reported while retaining copied files and successful conversions.
A single model import bakes geometry and copies supported referenced textures;
external files (such as a glTF .bin) must exist beside the source during import.

## Meshes and materials

New imports use `.mesh` for a single geometry-only mesh (no textures, bones or
animations), and `.model` for textured, skeletal, animated or multi-part models.
Both remain a single container with virtual mesh, material, texture and animation
subassets. Expand the model's arrow in the Asset Browser to access them;
no generated folder or sibling material/texture files remain after a successful
single-model conversion. Older `.lemesh`/`.mesh` separate-file layouts still load.
Container references use `Model.model#Member.ext` (or legacy `.mesh` owners);
move/copy/rename the owner rather than trying to move a virtual member separately.

Mesh parts and material assignments are preserved. Normals and the first UV
channel are imported; absent normals are generated. Point/line-only models are
rejected. Limits include 500,000 triangles total, 1024 mesh parts, 256 MiB per source
and 256 MiB of packed JSON, with a 32 MiB encoded-image budget per texture.

Basic diffuse colors, diffuse textures and normal maps are converted. Compressed
PNG/JPEG-compatible embedded textures are copied; uncompressed embedded textures
are written as TGA. Unsupported or missing textures are listed as import warnings
and fall back to material color. This is **not full PBR conversion**: metallic,
roughness, opacity/blending, special shaders, layered/procedural textures and other
source-specific material features are not reproduced. Edit virtual `.mat` subassets
in Inspector. Source cameras/lights are not instantiated. Imported clips use the
Animation component and existing cross-fades. The controller-backed Animator can
drive this player; AnimatorSheet and additive blending are not supported.

Drop a bundle into Scene, double-click it, or use **Instantiate in level**. This
creates an **empty root GameObject named after the model** with one child per mesh,
each with its own material reference. No Collider or RigidBody is added; add
collision components explicitly when needed. Source node nesting is flattened below the root. Old version-1 `.lemesh`
assets remain supported and instantiate as a root with one mesh child.

## Import settings and Transform scale

Single-click a model in Assets to open **Model import settings** in Inspector.
Set **Import scale** (0.000001–1000000) and click **Apply import scale**. It scales
geometry before the object's Transform, allowing very small models without
fighting the Transform editor's minimum scale. All instances update; associated
Box collider bounds are refitted. Mesh colliders rebuild using the new geometry.
Mesh-part assets share their parent bundle's import scale. Changing this shared
asset setting is saved immediately, not recorded as a scene Undo operation.

MeshRenderer's Model asset picker can assign geometry to existing objects. A
single MeshRenderer has one material; instantiate a bundle to retain its separate
materials. Selecting a primitive clears the model reference. GPU geometry is
cached and refreshed after in-editor import-setting changes. External geometry
edits require reimport/project reload. Assets and references travel with Save As,
levels and prefabs; scene formats JSON 14 / legacy text 19 persist mesh sources and detail (old convex settings migrate).

See [scripting](scripting.md) for `shape = "Mesh"` and
static triangle-mesh sources. The **Mesh detail** slider (2–15, default 8)
clusters vertices at lower values; 15 preserves original triangles. Simplification
can remove small details. Rendered geometry is unchanged.

Blender `.blend` import is disabled in Assimp and rejected by the asset importer,
including directory imports that contain Blender files. Export to glTF/GLB or OBJ first. Cached, fixed-size model icons frame the full geometry independent
of import scale. Hover previews appear after 1.5 seconds.

Assimp's bundled notice is in `data/license/assimp.txt`. Model files themselves
remain subject to their creators' licenses.

### Animation names, previews and loading

Imported animation labels retain their source names. Their virtual `.leanim`
filenames also use those names, replacing reserved filename characters and adding
` (2)`, ` (3)`, etc. only to distinguish duplicates. Unnamed clips use `Animation`.
Existing imported files and saved references are not renamed automatically.

Model icons are 128×128. Hover/detail model images remain 384×288. Completed
previews of self-contained v2 containers are cached under the project's
`.cache/thumbnails` directory, validated against the container's timestamp and
size. Older externally linked models, prefabs and terrain are not persistently
cached because their external dependencies may change independently. Texture
thumbnails already use a project-local 128×128 cache; decoding and cache reads now
run lazily on the shared CPU worker pool, with one pending texture/material job per
cache. Material sphere icons also persist, tracking their albedo dependency.
GPU uploads remain on the main thread. Clearing `.cache/thumbnails` is safe and
forces regeneration (also useful after changing built-in preview lighting/shaders).

Model icon creation is limited to one new entry every 50 ms and one icon render
per frame. Mesh decoding for preview bounds uses the existing background loading
path, rather than synchronously creating the entire GPU mesh during selection.
The MeshRenderer material Inspector caches material properties rather than
re-reading the packed model each frame. Embedded member reads share one bounded
immutable container snapshot across threads; disk metadata and engine writes
invalidate it. Large containers remain readable without being retained there.
JSON parsing already uses SIMD via simdjson; vertex validation now also uses
SSE2 on supported x86 builds, with a portable scalar fallback. Scene picking
intersects four triangles per SSE2 batch with scalar tails/fallback. Transform
selection bounds reuse asynchronously loaded renderer bounds instead of decoding
the selected mesh again. These changes do
not eliminate disk, decompression, JSON DOM conversion or GPU-upload costs, and
no loading speedup has been benchmarked.

## Zstandard asset storage

Newly imported/resaved `.mesh`, `.lemesh`, `.leanim`, `.terrain`, `.mat`, `.prefab`
and `.controller` documents use the existing `LEMZ0002` CBOR/Zstandard envelope.
The shared writer applies this to embedded-model edits as well, preserving compressed
storage on save. Old JSON and zlib-compressed engine assets remain readable; no
bulk migration or source-file changes occur. Reimport/resave to convert old assets.

Compression uses Zstd level 22 with an 8 MiB window, bounded hash/chain tables,
a single compression worker and frame checksums. These limits intentionally differ
from unrestricted ultra-level defaults to avoid excessive compression workspace.
Compression may take longer and cannot guarantee the mathematically smallest file.
Decompressed-size limits remain enforced by each asset reader.

Exported game chunks use the same high-effort Zstd settings, covering all packaged
file types. PNG retains its required DEFLATE encoding; WAV/OGG/MP3/FLAC, image files,
OBJ/glTF/GLB and scripts are not replaced with incompatible Zstd-wrapped source files.
Their bytes are covered by Zstd when packaged for game export. Config/project JSON
remains editable, rather than being indiscriminately converted to binary.

Disk compression does not reduce the size of decoded PCM, live mesh buffers or
animation data. JSON parsing now releases its input/tape workspace after each parse,
instead of retaining the largest allocation on every worker. This addresses retained
CPU RAM independently of compression. Runtime RAM still depends on loaded assets,
GPU-driver allocations and scene complexity; no fixed RSS reduction is promised.
