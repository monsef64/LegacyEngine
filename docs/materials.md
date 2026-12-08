# Materials

Create a **Material (.mat)** from the Asset Browser's **Create** context menu,
then assign it using the **MeshRenderer → Material** dropdown or drag the asset
onto that slot. An empty slot also offers **Create Material** (seeded with the
mesh's current color/specular). Materials are owned by the project's `Assets`
folder, use numeric duplicate suffixes, and persist as readable JSON.

Expand **Material properties** in MeshRenderer to edit the shared asset:
- **Diffuse** (default): color, albedo texture, UV tiling and specular.
- **Diffuse Bumped**: the same controls plus a tangent-space **Normal map** and
  normal strength. Use OpenGL-style (+Y/green-up) normal maps; this is normal
  mapping, not grayscale height/displacement mapping.
- **Diffuse Transparent**: Diffuse lighting with the albedo texture's alpha channel.
  Choose this for PNG/TGA images with transparent or semi-transparent pixels.
- Texture dropdowns accept PNG, JPEG, BMP and TGA; you can also drag textures
  from the Asset Browser. `None` removes a texture. All built-in solids and the
  plane have UVs. Diffuse and Diffuse Bumped remain opaque; Diffuse Transparent uses blended texture alpha, while Trees uses depth-writing alpha cutout.

Inspector edits save to the shared material asset and affect its users. Asset-file
edits are not scene undo operations. Old projects without material assets retain
inline color, checkerboard and specular settings. The MeshRenderer handle exposes material/model asset paths, color and specular.
Color/specular writes set per-instance overrides; assigning material clears them.
Deep material-asset editing is not bound. See [component bindings](components-scripting.md).

Rendering uses full-resolution textures with mipmaps and repeat wrapping (not
Asset Browser thumbnails); each image is limited to 32 MiB encoded and
4096×4096 pixels. The GPU texture cache is capped at 128 MiB/128 entries and
checks changed files once per second. Material assets refresh within 250 ms;
missing/invalid assets report errors and fall back safely. Large first-use
texture loads are synchronous. No custom GLSL, height maps, or
standalone texture-loading scripting API is included.

## Texture alpha and lighting

Use the Inspector's Shader dropdown or:

All rendered triangle meshes receive enabled directional, point and spot lights
through their material; an empty GameObject has no visible surface to light.
Transparent meshes also receive these lights and opaque-object shadows. Opaque
geometry renders first; transparent objects are sorted back-to-front by their
origin distance and blended with depth testing enabled and depth writes disabled.
Zero-alpha pixels are discarded. Transparent surfaces do not cast shadows, to
avoid fully opaque silhouettes from alpha images. Object-level sorting cannot
perfectly resolve intersecting transparent meshes or self-overlapping surfaces;
there is no order-independent transparency or colored/transmissive shadowing.

## Asset thumbnails and hover preview

Material files show a lit sphere thumbnail in either Asset Browser view. Hover
the material tile/row for a larger 240 × 240 preview. The lightweight preview
approximates material color, albedo texture and specular; it is not a full shader,
normal-map, transparency or scene-lighting preview. Inspect the material on a
mesh in Scene/Game to judge its final appearance.

Thumbnails are cached with bounded update/decode work. Material edits and albedo
file changes invalidate the preview; a large folder may populate over several
frames. Missing/invalid assets may display a file icon instead.

## Material picker and texture inspection

MeshRenderer shows its assigned material and a **...** button. Use that button
to open **Select Material**, a preview-tile window, rather than a long material
dropdown. Choose a tile or None to clear the slot; asset drag/drop still works.
Material/texture thumbnails are now 128 × 128, and textures (including `.hdr`
panoramas) have enlarged hover previews in Assets. HDR thumbnails are LDR
display approximations; judge exposure in the actual skybox renderer.

## Transparent material opacity and baked normal detail

Static baked lighting retains mapped-normal diffuse detail by comparing mapped
lighting with the geometric-normal lighting used by the atlas. This is an
irradiance-weighted approximation for overlapping baked lights, not a directional
lightmap format. Project save/load accepts both current PNG and older TGA lightmaps.

## Stochastic Texture Sampling

This is UV-based anti-tiling, not triplanar projection. It does not fix bad mesh UVs
and costs more texture fetches than Diffuse/Diffuse Bumped. Existing shader choices
and saved materials keep their behavior; the new shader is a separate opt-in mode.

## Luau availability

This page describes native editor/component behavior. Typed component handles and
the supported subset of fields/commands are listed in the
[component scripting catalog](components-scripting.md). Editor tools, asset arrays
and runtime internals are not automatically reflected. See also the
[base API reference](scripting-reference.md) and [Learn Luau](learn-luau.md).

## Lossless texture compression on import

Individually importing a PNG, JPEG/JPG, BMP or TGA through the Asset Browser or a
file drop produces an engine-owned `.letex` asset. The original source is not
modified or deleted. Folder imports preserve raw files and companion paths;
import a texture individually to produce the compressed form. Existing raw
textures and model-embedded images remain supported and are not rewritten.

The `.letex` envelope stores the **original encoded file bytes**, not a resized or
re-encoded image, using checksummed Zstandard level 22 with a bounded 8 MiB window.
It preserves existing alpha, metadata and source precision in the stored payload.
An originally lossy JPEG stays lossy; the wrapper adds no further quality loss.
PNG/JPEG files are already compressed, so additional size reduction is not
guaranteed, and the wrapper can be larger. External tools should use the untouched
original file, not `.letex`.

Material albedo/normal maps, light cookies, lightmap references, cubemap faces,
texture pickers, thumbnails and previews accept `.letex`. Exported projects retain
the compressed asset and decode it on demand. Import retains the existing
4096 x 4096 texture and 32 MiB encoded-input limits. The reader bounds expanded
bytes and rejects invalid headers, checksum failures, truncation and trailing data.
Name collisions create numbered files; failed writes leave no published asset.

This is disk compression only. It does not change the existing runtime pixel
conversion, mip-generation policy, GPU texture format or decoded RAM usage.
HDR panoramas use the separate [`.lehdr` skybox format](skybox.md#hdr-compression-during-import).


## Trees / leaf cards

Choose **Trees** in a material's Shader selector (or a MeshRenderer override).
This mode uses the albedo texture's alpha as a **0.4 cutout**, multiplied by the
material Alpha control, rather than blending entire trees. Transparent texels
write neither colour nor depth. Cards are two-sided, with back-face normals
corrected before tangent-space normal mapping. Normal map, normal strength, UV
tiling, tint, lighting and specular controls are supported. Ordinary placed tree
meshes also use matching two-sided alpha-cutout realtime shadow silhouettes and
are excluded from solid occlusion-bake occluders.

Trees stays in the opaque depth-writing render queue so compatible meshes and
materials reuse the existing GPU-instancing batches when **GPU Instancing** is
enabled. Distinct meshes/materials, skinned meshes and lightmapped objects retain
the renderer's existing batching restrictions; this does not merge unlike trees
or introduce per-tree transparency sorting. Use Diffuse Transparent instead for
true partially translucent surfaces.

Terrain-painted trees retain their separate instanced foliage pass and now read
normal maps, normal strength, tiling, material opacity and diffuse alpha from their
model materials. That lightweight pass uses two-sided ambient/directional-style
foliage lighting, not the full placed-mesh lighting/shadow pipeline.

Scripts can select the material with `mesh:setMaterialShader("Trees")`.
