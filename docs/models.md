# Importing static and animated 3D models

Use **Assets > Import > Files / Models** for **OBJ, FBX, M3D and VOX**.
Original model files remain in their source formats, byte-for-byte. No `.mesh`,
`.model`, `.lemesh` or hidden converted cache is generated on disk. Format-specific loaders decode
geometry, materials, skeletons and supported animation data in memory as needed.
Existing converted engine model assets remain readable for backward compatibility.

## Directories and destination folders

**Import > Directory (full structure)** copies a folder and all its descendants
into the currently open Assets folder, preserving nested and empty directories.
OS file/directory drops use that same current folder, not the Assets root. Name
collisions receive numbered suffixes; existing files are never overwritten.
Symbolic links and recursive imports into the source are rejected. Limits are
10,000 files, 1 GiB total, and 256 MiB per file. Copy failures remove the incomplete
new destination. Source files/directories are never modified.

Directory imports copy the tree unchanged and preserve dependency layouts. Single
model import copies the original plus companions discovered by the format loaders (OBJ MTL, FBX
buffers/images, M3D external textures). Keep dependencies under the source model's directory;
paths escaping it or colliding with existing destination files are rejected. Use
**Import Directory** for complete multi-model packs. Existing files are never
silently overwritten. Source edits can change virtual subasset names/references.

## Meshes and materials

Expand the original source file in the Asset Browser to inspect virtual mesh,
material, texture and animation subassets. For example,
`Models/Character.glb#Walk.leanim` or `Models/Character.glb#Mesh_0.mesh`.
These are in-memory views, not converted files. Virtual `.mesh` names identify
geometry inside the original source; there is no physical engine mesh file.
Move/copy/rename the source owner rather than an individual virtual member.

Original-model subassets are read-only. Model import scale is stored separately
in a small `<source filename>.import.json` sidecar; original model bytes stay unchanged.
Instance Transform scale remains independent. Use standalone material/animation assets for
editable overrides; the engine refuses to write JSON/compressed bytes into a
source model. Legacy engine containers keep their existing editable behavior.

Mesh parts and material assignments are preserved. Normals and the first UV
channel are imported; absent normals are generated. Point/line-only models are
rejected. Limits include 500,000 triangles total, 1024 mesh parts, 256 MiB per source
and 256 MiB of decoded model data, with a 32 MiB encoded-image budget per texture.

Basic diffuse colors, diffuse textures and normal maps are decoded. Embedded
textures are exposed in memory without writing extracted image files. Unsupported or missing textures are listed as import warnings
and fall back to material color. This is **not full PBR conversion**: metallic,
roughness, opacity/blending, special shaders, layered/procedural textures and other
source-specific material features are not reproduced. Use standalone `.mat` overrides for editable source-model materials. Source cameras/lights are not instantiated. Imported clips use the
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

Blender `.blend` import is unsupported and rejected by the asset importer,
including directory imports that contain Blender files. Export to FBX or OBJ first.

Loader notices are in `data/license/model-loaders/` and provenance is recorded
in `third_party/model_loaders/UPSTREAM.md`. Model files themselves
remain subject to their creators' licenses.

### Animation names, previews and loading

Imported animation labels retain their source names. Their virtual `.leanim`
filenames also use those names, replacing reserved filename characters and adding
` (2)`, ` (3)`, etc. only to distinguish duplicates. Unnamed clips use `Animation`.
Existing imported files and saved references are not renamed automatically.

The asset browser and reference pickers use type badges, not generated thumbnails.
Importing, browsing, hovering and selecting assets do not render preview scenes.
There is no editor thumbnail inventory scan, warmup queue, image readback, or disk
thumbnail generation. Prefabs likewise have no generated thumbnail or hover preview.
Old `.cache/thumbnails` files are unused by the editor and may be deleted manually.

Double-click a texture, material, model/mesh or skybox, or choose **Open viewer**
from its context menu, to inspect it explicitly. Models open an orbitable 3D
viewer with **Model settings** and a bottom animation player when clips exist
(clip selection, play/pause/stop, time scrubbing, loop and cross-fade controls).
Materials use a lit sphere; skyboxes and HDR panoramas use an orbitable 3D view;
ordinary textures display at their original aspect ratio. Closing a viewer releases
its temporary scene and render target on the next frame. Shared renderer caches
and assets owned by the level or Undo history have independent lifetimes.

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

Newly saved standalone or legacy `.mesh`, `.lemesh`, `.leanim`, `.terrain`, `.mat`, `.prefab`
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
OBJ/FBX and scripts are not replaced with incompatible Zstd-wrapped source files.
Their bytes are covered by Zstd when packaged for game export. Config/project JSON
remains editable, rather than being indiscriminately converted to binary.

Disk compression does not reduce the size of decoded PCM, live mesh buffers or
animation data. JSON parsing now releases its input/tape workspace after each parse,
instead of retaining the largest allocation on every worker. This addresses retained
CPU RAM independently of compression. Runtime RAM still depends on loaded assets,
GPU-driver allocations and scene complexity; no fixed RSS reduction is promised.


## Source formats and runtime cost

Original sources and their external companions are packaged unchanged in exports
(with outer Zstd chunk compression). Export dependency discovery uses the format loaders for
buffer/material/texture files, including binary FBX/M3D inputs; the standalone
player uses the same loader. Update the player template when rebuilding.

Source loading avoids disk conversion, not in-memory decoding. It can take longer
and use more transient RAM than preconverted assets. Shared decoded containers
are cached in memory, with source/companion size and timestamp invalidation. Large
sources still have decoding and geometry limits. Source format support is not a
promise of all format features: source cameras/lights, morph animation and full PBR
remain unsupported. Inspect geometry, materials, skeletons and animation on desktop.


### Source model scale without conversion

Select the original model in Assets, change **Import scale**, then click
**Apply import scale**. This writes only a versioned `LegacyModelImport` JSON
sidecar, for example `Character.glb.import.json`, containing `importScale`.
It never writes converted vertices or animation data. Scale applies to decoded
geometry and animations through the same existing import-scale path; shared model
instances and fitted Box collider bounds update together. Valid range is
0.000001–1000000; nonfinite/out-of-bounds scaled coordinates are rejected.

The sidecar travels with normal single-file import, editor rename/move/duplicate
and export dependency discovery. Keep it beside the original when copying files
outside the editor. Removing it restores the default scale of 1 on reload.
Source material/texture/animation members remain read-only.

Bone Attachments use a shared typed skeleton cache with node names, matrices and
animation keys. That cache no longer retains copies of model vertices, skin
weights or embedded image JSON. General rendering and animation now use compact
runtime records as described below; document-based tools still decode JSON on demand.

### Compact runtime models

The renderer retains typed runtime records, not loading JSON: part/LOD references,
scales, vertex counts, bone bindings and typed skeleton keyframes. Vertex/weight
streams are prepared on a worker and uploaded to OpenGL; upload staging arrays
are released after use. Instances reuse the same runtime records and skin sources.
Animation clips and interrupted crossfades also use typed skeleton/key data rather
than JSON trees. The profiler reports runtime records, pending skin arrays and
skin GPU buffers instead of labeling those data as model JSON.

The neutral import staging layer and legacy document reader still use transient JSON during loading.
The optional shared container DOM cache is released after runtime staging,
animation loading and embedded image byte extraction. Editor/import/physics APIs
can still request documents as needed; this is not a claim that the entire engine
is JSON-free or that load-time peak memory has been eliminated. Original-format
files and the scale-only settings sidecar remain unchanged.


## Format-specific loaders (Assimp replacement)

| Extension | Decoder | Engine integration |
| --- | --- | --- |
| `.obj` / `.mtl` | tinyobj_loader_c | Triangulation, groups/materials, normals/UVs and diffuse/bump maps; missing normals generated |
| `.fbx` | ufbx | Binary/ASCII FBX, scene transforms, polygon triangulation, material groups, skins and baked transform clips |
| `.m3d` | m3d.h | Binary/ASCII Model3D, triangle materials/textures, skinning and action keyframes |
| `.vox` | vox_loader | One MagicaVoxel volume, visible surface mesh, palette colors/alpha converted into material groups |

Assimp is no longer fetched or linked. zlib remains a standalone dependency for
engine documents, not a model importer. glTF/GLB and IQM are not supported by this
checkout. Existing glTF-backed projects must export their source to FBX or OBJ
and reassign references; changing a filename extension is not conversion. Previously
cooked engine-native model containers remain readable.

### Boundaries and material conversion

- OBJ texture paths resolve relative to the source model directory. Keep companions
  below that directory; filesystem links, absolute paths, network URIs and escapes
  outside it are rejected. Reading OBJ/MTL does not change the process directory.
  Tinyobj's triangulator is not a general-purpose robust tessellator for arbitrary
  self-intersecting/nonplanar polygons; export triangulated meshes for predictable results.
- FBX uses ufbx for binary/ASCII scenes, mesh instances, geometric-transform and
  scale-inheritance helper nodes, linear/rigid skins, and baked TRS animation clips.
  Coordinates are converted to right-handed Y-up metres. Polygon faces are
  triangulated; export pre-triangulated meshes for predictable results.
  Dual-quaternion skinning, multiple skin deformers per mesh, morph targets,
  geometry caches and polygon holes are rejected explicitly.
- FBX material conversion approximates diffuse/base color, opacity and normal maps.
  Full FBX/PBR shading, vertex colors, lights/cameras and animated material
  properties are not reproduced. Embedded images or secure relative texture
  companions are supported. Absolute paths and directory escapes are rejected.
  Named UV sets and texture transforms are baked into one UV channel; diffuse and
  normal maps must share their mapping. Layered/procedural texture combinations
  without a single underlying file are rejected.
- FBX curves are baked through ufbx at 60 Hz where needed and played with the
  engine's vector/normalized-quaternion interpolation. This approximates source
  interpolation between samples. The existing combined animation-key limit applies.
- M3D uses its declared metre scale for positions/bone translations, material
  colors, embedded PNG or external textures (packed as TGA), and authored action
  timestamps. Procedural shapes and per-vertex color gradients are not reproduced
  by the triangle/material bridge. Decoder warnings/errors reject incomplete models.
- VOX supports one SIZE/XYZI model, versions 150/200, dimensions up to 256 per axis,
  and custom/default palettes. Multi-volume PACK files are rejected. A single
  model in a file with nTRN/nGRP/nSHP chunks imports in local space with a warning:
  graph transforms, instances, animation and advanced voxel materials are not
  applied. The loader uses Y-up geometry and its 0.25-metre voxel scale; engine
  Import scale remains available. Generated indices are widened to 32 bits to avoid
  wrapping at 65,535 vertices; existing generated geometry/part caps still apply.

Sources are preserved byte-for-byte, and the shared compact cooker still supplies
mesh chunks, LOD generation, mip generation, virtual subassets, reference rebasing
and exports. Format-specific parsers still allocate staging data; this change is
not a claim of bounded-memory streaming or measured performance/size savings.

**Verification:** no builds, compilation, tests or runtime checks were performed
for this loader migration, per instruction. Formatting and static source/diff
inspection do not establish that every format works end-to-end.


### Import error details

The editor captures the model converter's stderr while it runs and includes its
last 16 KiB in the import error instead of only saying “check stderr.” Import
failures also log immediately to the editor process terminal, including failures
from a job that finishes after switching projects. Exit codes and missing-output
errors remain visible. Output capture is drained continuously to avoid a full-pipe
stall; terminal control bytes are removed from captured diagnostics.

Engine ERROR/FATAL log lines are red on interactive terminals (native console
colors on Windows, ANSI on POSIX). Redirected output stays plain text. NO_COLOR
or TERM=dumb disables coloring. The standalone --convert-model error path uses
the same terminal formatter, even though it does not initialize the editor.

These diagnostic/UV compatibility edits have not been compiled or run. A specific
model import failure still requires its full captured error or source file to establish
the root cause; no blanket compatibility claim is made.


### Optional texture mip decode failures

The offline mip decoder supplies the full realloc contract to stb_image, including
realloc(NULL, size) for the first PNG IDAT allocation. The generic tagged allocator
cannot infer a tag for a null pointer, so the stb adapter performs that initial
allocation explicitly with its Staging tag.

If image header/pixel decoding still fails, conversion retains the original
encoded image and material reference, omits precomputed mips for that texture,
and records a warning with the texture member and stb failure reason. Successful
conversion warnings are also emitted to converter stderr and relayed by the
editor as warnings. A malformed/unsupported original texture may still fail to
render; this fallback only makes optional mip decoding nonfatal. Allocation errors
while building later mip levels or packing the model still propagate normally.
This fix was statically inspected only; no compilation or runtime checks were run.

### Packed-member paths during Play preload

Dependency traversal resolves a packed model's container before adding its
virtual mesh/image/animation members to preload. A local `file.lemesh#Walk.leanim`
reference inside `Models/file.lemesh` becomes
`Models/file.lemesh#Walk.leanim`; it must not also enqueue a nonexistent
`Assets/file.lemesh` alias. Only candidates whose containers were found in the
asset inventory are published as packed-member dependencies. Paths retain their
actual normalized asset-relative location in exports too.

Before staging packed members, level preparation skips members whose container
or baked member is missing, with a warning. These probes do not suppress malformed
containers, unsafe paths or permission/I/O failures. This
addresses stale/misresolved references rather than creating replacement files or
modifying source models. The patch was statically inspected only; no builds or
runtime checks were performed.

### Model and mesh residency budgets

Model/mesh CPU and GPU residency are accounting-only: model uploads, skinning
buffers and mesh clones are not rejected or deferred by configured resident-cache
byte ceilings, and their usage is excluded from shared cache admission totals.
Usage counters and reclaimable-cache cleanup remain available. Actual allocation
failures still propagate; removing admission ceilings cannot guarantee unlimited
RAM or VRAM. Other resource domains keep their budgets.

Model decoding, cooking, model-container/mesh reads and writes also bypass the
shared Documents, Staging and total tracked-RAM admission ceilings. Their JSON
DOMs, source buffers, codec workspaces and decoder reservations are classified as
accounting-only Meshes allocations within a nested thread-local model scope.
Escaping allocations retain their actual accounting tag, including when freed
later or on another thread. Unrelated document, texture, HDR and audio work keeps
its existing limits. Textures embedded/processed as part of a model are included
in that model operation; standalone texture streaming remains separately budgeted.

Import file/count limits, format/decompression output validation, overflow checks
and bounded per-frame streaming work remain in place. These are file/format safety
checks, not model/mesh RAM admission ceilings. The legacy `meshes` configuration
key remains accepted but does not impose a CPU RAM ceiling.

## Asset deletion and retained memory

Asset revision changes (including Trash/delete, import, undo and redo) now detach
renderer cache owners at the start of an active GL frame, even if Scene/Game
views are not drawn. Pending upload destinations, model/skin records, materials,
textures, skyboxes and the optional retained model-container DOM are invalidated.
Explicit asset viewers release their temporary Worlds, texture-cache owners and
framebuffer attachments when closed or when the project changes. No background
thumbnail scenes, readback buffers or thumbnail-write queues are created.

Prepared meshes use generation-checked reusable mesh slots, just like cloned
meshes, avoiding append-only slot growth across repeated load/delete cycles.
Asset invalidation also releases high-water visibility/transparent/shadow draw
scratch capacity; ordinary frames continue reusing their buffers.

This is ownership-aware cleanup, not a global garbage collector. Running workers
can finish before their abandoned payloads are destroyed, the GL lifetime cache
retires resources incrementally, and Undo/live components can legitimately hold
resource leases. Those owners are not forcibly invalidated. Native allocators
and graphics drivers may retain freed backing pages, so a flat RSS graph alone
is not proof of a leak, nor does releasing a cache guarantee an immediate RSS drop.
These fixes were statically inspected only; no leak-free claim or measured RAM
reduction is made without runtime profiling.

For the proposed fully offline, quantized, streamed replacement pipeline and a
calculated byte-by-byte memory example, see [Offline model asset pipeline](model-asset-pipeline.md).
That new wire format and runtime are a design, not already implemented features.

## Demand-driven GPU uploads

The proactive/always-resident GPU policy has been removed. Geometry uploads are
requested by camera/shadow demand and LOD selection. Play does not preload every
static streamed mesh or LOD. Skin input uploads occur when needed for animation.
Normal GPU rendering/skinning, bounded render-thread transfers, unload cleanup,
and the asynchronous viewer loading-state fix remain in place.

The last standalone source decoders are restored: OBJ, FBX (ufbx), M3D and VOX.
Assimp and glTF/GLB import are removed again. The dependency producer/consumer now
uses `dependencies-mygui-v2` to avoid collisions with historical SDK releases; the
MyGUI-enabled SDK must be built and published separately before binary-SDK mode is
available for this dependency set.
