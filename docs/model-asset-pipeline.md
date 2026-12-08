> Historical pipeline design notes: current source import uses Assimp restricted
> to OBJ, FBX and glTF/GLB. Active scene meshes are GPU-resident independently of
> visibility; see [models.md](models.md) for the current residency policy.

# Offline model pipeline: compact, streamed, CPU-discardable assets

## Status and goals

This document is a **proposed implementation design**, not a description of an
already implemented quantized codec. The current engine has an offline
`LegacyEngine --convert-model SOURCE OUTPUT.lemesh` cooker, independently
compressed model members/LODs, and render uploads that release staging arrays.
However, raw source models can still be parsed at runtime, model payloads still
pass through transient JSON/CBOR, and the current vertex encoding is
`f32le-p3n3uv2` (32 bytes). The new pipeline must remove those runtime paths for
exported games rather than simply rename glTF or compress the existing DOM.

Goals:

1. Parse glTF/GLB **only in the editor/build-time cooker**.
2. Stream small typed binary chunks without building a model-wide object tree.
3. Keep render vertices quantized through GPU upload; do not expand to float32.
4. Load only the required LOD/chunks, with a coarse fallback always available.
5. Keep collision/query data separate from render geometry.
6. Release CPU render copies after the last upload/consumer finishes.
7. Preserve explicit ownership and safe deletion/Undo; do not impose a new
   model-residency RAM ceiling. Limit work concurrency and wire chunk sizes instead.

## 1. Build graph and deterministic cooking

Introduce a build tool `LegacyAssetCook`, separate from `LegacyPlayer`:

```text
source .gltf/.glb + .bin + images + import settings
    -> dependency scan + content hash
    -> validate glTF/accessors/transforms/materials/skin data
    -> deduplicate vertices and optimize triangle/vertex fetch order
    -> generate render LODs + partition draw chunks
    -> quantize each chunk + compute bounds/error metrics
    -> generate independent collision/query representation
    -> encode/compress chunks, write manifest and checksums
    -> atomic publication into content-addressed build cache
    -> scene/export references rewritten to cooked asset IDs
    -> package only reachable cooked assets and their chunks
```

The cache key includes the source and **all** dependencies, importer/cooker
version, coordinate convention, scale, quantization error tolerances, LOD policy,
collision policy, material layout, target platform and codec versions. A settings
or dependency change invalidates the corresponding artifact. A failed cook never
replaces a working artifact. Hash and publish after validating the completed file.

A release export fails on uncooked/stale source references. It must not fall back
to glTF decoding on first load or bundle all source glTF sidecars. Editor preview
may use raw sources, clearly separate from the release runtime path.

Split targets into `legacy_model_cooker` (cgltf and other format loaders),
`legacy_model_runtime` (typed reader/streamer), and shared small wire definitions.
Break the current model/JSON target cycle. The release player links only the
runtime reader, **not** cgltf or the conversion bridge. This requires changes to
export dependency resolution and scene/prefab reference remapping, not just a
compiler flag.

## 2. Versioned typed binary format

Use a new `.lemesh` wire version identified by magic `LEMD0001`, distinguishable
from existing LEMZ/LEMC files. Never reinterpret old files as the new layout.

Fixed little-endian header:

- magic, wire version, header length, platform/layout flags;
- asset content ID, cooker version, dependency/build-key digest;
- bounded manifest location/length and chunk-table count;
- global bounds, LOD count and optional skeleton/collision IDs.

Small typed manifest/chunk records:

- mesh/submesh/material IDs and stable node hierarchy;
- per-LOD screen-space error, bounds and chunk range;
- chunk byte offset, stored/expanded lengths, codec, checksum and alignment;
- vertex/index counts, layout/stride, index width;
- position/UV decode scale and offset; normal encoding;
- optional skin/animation, collision and CPU-query chunk references.

A render chunk contains vertex and index streams, not JSON scalar arrays. Keep
chunk tables and hot metadata separate from payloads so bounds/LOD selection can
happen without reading vertex data. Never dump C++ structs or persist native
pointers. Validate counts, multiplication/addition overflow, offsets, overlapping
ranges, supported layouts, checksums and decompression lengths before upload.

Use independently compressed chunks (initially bounded-window Zstandard;
meshoptimizer vertex/index encoding can be evaluated separately). Do not wrap the
whole model in one solid compressed stream. Keep the coarsest LOD and manifest
cheap to fetch. If the game package adds encryption/compression, preserve
per-chunk random access and authentication rather than forcing whole-file reads.

## 3. Quantization and GPU layout

Example static vertex layout (16 bytes instead of the current 32):

| Attribute | Encoding | Bytes |
| --- | --- | ---: |
| Position | 3 x uint16, affine decode within chunk bounds | 6 |
| Normal | octahedral 2 x snorm16 | 4 |
| UV | 2 x uint16, affine decode within chunk UV bounds | 4 |
| Alignment/reserved | explicit zero padding | 2 |

For each position axis, `p = min + q * extent / 65535`. Maximum nearest-rounding
error per axis is `extent / (2 * 65535)`. A 100 m extent gives approximately
0.763 mm per-axis error; a 10 km extent gives 7.63 cm. Partition very large meshes
and preserve a higher-precision escape layout when the configured error target
cannot be met. Degenerate axes have zero extent and decode to the stored minimum.

Affine UV bounds support negative/tiled UVs; a simple [0,1] clamp would be wrong.
Large UV ranges may need another partition or float32 escape layout. Measure
normal angular error and image-space UV error during cooking. Preserve seams,
hard edges, material boundaries and mirrored tangents. A tangent/color stream is
optional and changes the stride; do not silently discard attributes used by a
material. Quantization is **lossy within declared error tolerances**, unlike the
lossless on-disk `.letex`/`.lehdr` wrappers.

Partition draw chunks to at most 65,535 unique vertices when uint16 indices are
used. Remap vertices locally and duplicate boundary vertices as needed. For a
chunk where duplication/draw overhead outweighs savings, retain uint32 indices.
Never truncate an index to fit. Optimize index/vertex order after each LOD is built.

OpenGL 3.3 can fetch normalized short attributes directly; shaders apply decode
scale/offset and octahedral normal reconstruction. Add an explicit vertex-layout
ID and shader variant. The runtime must not inflate packed vertices into the
existing `Vertex` array or the intended memory/bandwidth gain disappears.

Skinned meshes use a separate layout: for example base 16 bytes plus four uint16
joints and four unorm8 weights, padded to 32 bytes. Do not silently truncate
arbitrary influence counts: require an authored/cooker policy and validate the
resulting deformation error, or choose a larger layout. Skeletons and animation
tracks are separate shared chunks. The existing GPU-skinning path writes float32
vertices; migrating its input/output and clone behavior is a separate required
step. Do not advertise static-mesh savings as identical skinned-mesh savings.

## 4. LOD generation and demand loading

Cook, for example, LOD0/1/2/3 at approximately 100%/50%/20%/5% triangle density.
Use measured geometric error and silhouette/material constraints, not ratios
alone. Store each LOD in independently seekable chunks; do not decode LOD0 in
order to reach LOD3. Record bounds and screen-space error in the manifest.

Runtime state machine:

```text
Unloaded -> manifest ready -> coarse LOD requested -> upload pending -> resident
                          -> desired LOD requested -> upload -> publish atomically
                          -> old LOD released after users/fences retire
```

Choose LOD from projected error and viewport height. Use hysteresis to prevent
oscillation, prioritize visible objects, and prefetch likely upgrades. Keep the
previous/coarse LOD drawable until the replacement is ready. Never block the
render thread waiting for disk or decompression. Share resident chunks across
instances; keep only instance transforms/animation state per object.

Use a small reusable upload-page pool, bounded concurrent decode jobs and the
existing per-frame work scheduler. For example, two 2 MiB decoded pages plus a
256 KiB compressed input page; actual codec/context memory is additional and
must be measured. Subdivide larger wire payloads to fit the page protocol rather
than rejecting the whole model by a new RAM quota. Reuse/free pages after upload
completion. Adjacent LOD overlap during transitions is intentional; do not keep
all LODs resident forever. Blending/dithering LODs costs temporary VRAM and draw
work; an atomic switch costs less but may visibly pop.

## 5. Separate collision and gameplay data

Generate collision from authoring collision geometry or an independently
simplified watertight/validated proxy, not whichever render LOD happens to load.
Preserve important openings, walkable surfaces and collision tags. Save position
and index data only: no normals, UVs, materials or skin weights.

- Static environment: simplified triangle mesh and optionally platform/version-
  matched prebuilt acceleration data where the physics library supports it.
- Dynamic bodies: convex hulls/convex decomposition; do not use a concave render
  triangle mesh as a general dynamic-body substitute.
- Detailed gameplay raycasts/deformation: explicitly opt into a separate CPU
  query/deformation stream. Do not keep full render arrays for every model.

Share immutable collision shapes across instances; retain per-body transforms
and physics state separately. Shape memory is owned by physics until its last
body is destroyed. Release raw collision input after shape construction only if
the physics API owns/copies it. Jolt cooking/BVH memory is **not** included in raw
geometry byte estimates. Rebuild platform-specific cooked shapes when physics
version/ABI changes. Bounds and ray-query error tolerances need separate QA from
visual simplification tolerances.

## 6. CPU ownership, uploads and deletion

Each load ticket owns immutable metadata plus exactly its currently needed
compressed/decoded pages. Upload the packed layout directly to GPU buffers.
For `glBufferSubData`/ordinary client-memory upload, release source bytes after
the API has copied them; persistently mapped/staging-PBO uploads require the
appropriate fence before reusing their staging ranges. Never free a buffer still
being read by a worker, DMA operation, physics shape or gameplay subscriber.

After upload, retain only GPU handles, bounds, decode constants, material IDs,
LOD/chunk state, and any requested skeleton/collision/query metadata. Release
source blobs, glTF accessors, JSON/CBOR DOMs, cooked-file copies and expanded
vertices/indices. Avoid loading the complete cooked file into a vector before
seeking chunks; use offset reads or mapped pages with explicit lifetime. Mapped
file size, OS page cache and process RSS are different measurements.

Deletion invalidates the asset generation and detaches cache owners on the GL
thread. Remove pending result destinations so an old job cannot republish deleted
content. Jobs already executing may finish and then release their payloads;
cancellation is cooperative, not unsafe thread termination. Release GPU owners
through the existing lifetime/fence mechanism. Invalidate previews, materials,
skyboxes, collision/query caches and dependent package references too.

Undo and live object/physics references are legitimate remaining owners, not
leaks. Do not clear Undo or invalidate a live shape merely to force RSS down.
Offer a separate, explicit history-trimming action if desired. Deleting a file
from disk or clearing an STL container does not guarantee immediate RSS reduction:
allocators retain arenas and the graphics driver retires objects asynchronously.

## 7. RAM and VRAM accounting example (calculated, not benchmarked)

Assume a **static** model with 1,000,000 unique vertices and 2,000,000 triangles
(6,000,000 indices), with position/normal/UV only. Textures, tangents, animation,
allocator overhead and native physics shapes are excluded. This is a proposed
wire-format example, not a claim that current legacy-format count caps allow it.
Decimal MB are used below; 56 MB is approximately 53.4 MiB.

| Step | Geometry bytes | Saving / trade-off |
| --- | ---: | --- |
| Baseline float32 vertices (32 B) + uint32 indices | 56 MB | 32 MB vertices + 24 MB indices; excludes glTF parser/source copies |
| Packed vertices (16 B), uint32 indices | 40 MB | 16 MB saved, 28.6%; shader decode and quantization error |
| Packed vertices + chunk-local uint16 indices | about 28 MB | about 28 MB saved, 50%; boundary duplication and extra draws not included |
| Only ~5% coarse LOD resident | about 1.4 MB | 95% below packed full detail, 97.5% below baseline; reduced visible detail |
| All four packed LODs stored, ratios 1/.5/.2/.05 | about 49 MB before compression | More disk than packed LOD0 alone; do not keep all four in RAM/VRAM |
| Full-detail CPU render arrays after upload | 0 MB persistent | Up to 56 MB baseline CPU render copies removed; metadata/pages remain |
| Collision: 30k vertices, 60k triangles, float32 XYZ + uint16 indices | 0.72 MB raw | 0.36 MB positions + 0.36 MB indices; native physics shape/BVH extra |

For comparison, collision using the baseline full visual mesh's positions and
uint32 indices would take 36 MB raw. The example 0.72 MB proxy is 98% smaller,
but loses geometric detail and must be validated for gameplay. Loading packed
LOD0 and LOD1 simultaneously can take approximately 42 MB of GPU geometry before
duplication, even though final LOD0 alone is 28 MB.

Savings **must not be added blindly**: the quantization rows are alternative
representations, LOD savings apply to the chosen representation, and removing CPU
copies does not remove the corresponding GPU allocation. Source glTF parse RAM
saved is the measured source buffers + parser structures + conversion workspace,
not a universal percentage. Independent lossless chunk compression reduces disk
I/O/storage; it does not reduce final GPU geometry or physics shape memory.

Peak CPU model memory becomes approximately:

```text
small manifest + active compressed pages + active decoded/upload pages
+ decoder workspace + requested skeleton/query data + native collision build peak
```

That is independent of the entire high-poly render mesh being resident as a CPU
array, but depends on concurrency, page sizes and physics cooking behavior.

## 8. Performance costs and staged rollout

Expected trade-offs (measure on target hardware):

- Cooking takes longer and produces platform/versioned derived artifacts.
- Smaller payloads reduce I/O; decompression consumes worker CPU.
- Quantized GPU fetch reduces bandwidth; shader decoding adds ALU/per-draw data.
- Small chunks improve memory granularity but increase draw calls and metadata.
- LODs reduce triangles/shading work, but streaming can pop or stutter without
  prefetch/hysteresis; temporary overlap raises peak VRAM.
- Discarded CPU render data cannot answer arbitrary geometry queries without a
  dedicated query stream or explicit reload. Avoid synchronous GPU readback.
- Collision proxies reduce shape memory/cooking cost but change contact accuracy.

Rollout gates:

1. Add/version typed wire format and offline cooker; retain legacy readers only
   in the editor during migration. Golden-file and corruption verification need
   explicit permission to run; none was executed for this design.
2. Implement packed static GPU layouts and chunk-local indices end-to-end.
3. Add coarse-first LOD streaming and generation-safe cancellation/deletion.
4. Add collision/query artifacts and ownership-aware CPU discard.
5. Split player/cooker targets, rewrite exports, and forbid source fallback.
6. Measure source/cooked bytes, peak tracked CPU bytes, process RSS, transient
   staging, GPU bytes, physics shape/build peaks, load latency and frame times.
   Check visual error, raycasts/collision, repeated delete/Undo/reimport cycles,
   pending-job deletion, project switching and corrupt/truncated inputs.

No end-to-end quantized runtime or measured saving is claimed until these stages
are implemented and validated on representative assets and target platforms.
