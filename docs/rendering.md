# Rendering and GPU instancing

## Automatic GPU instancing

**GPU instancing is enabled by default**, in both editor views and the standalone
player. Toggle editor views in **Editor Settings → GPU instancing**. It is a
per-user editor preference, shared across projects, not project data or an exported
option. Standalone players keep automatic batching enabled. Older project rendering
files remain readable, but their obsolete instancing option is ignored. New
`Settings/Rendering.json` files use version 7 and omit that option. Instancing does
not change, merge or rewrite scene geometry.

The opaque mesh pass groups compatible visible draws by:

- selected GPU mesh (after the existing per-view LOD selection);
- resolved material settings and texture/normal-map paths;
- checkerboard mode, layer/stencil reference and mirrored winding.

Groups with two or more objects use `glDrawArraysInstanced` under OpenGL 3.3.
Each instance uploads its model matrix and inverse-scale/rotation normal matrix,
so rotated, nonuniformly scaled and mirrored transforms retain their individual
position and lighting. Uploads are bounded to 1024 instances per draw. Singletons
retain ordinary draws. If the instance buffer cannot be created or the matching shader uniforms are
unavailable, ordinary draws are used rather than changing object transforms.

Frustum and baked-occlusion checks still run per object before batching. LODs are
view-local and never mutate scene components, physics meshes or shadow geometry.
Opaque batching may reorder coplanar geometry; do not rely on draw order to resolve
z-fighting. Distinct colors/material overrides remain separate batches.

## Paths that retain their existing renderer

- Transparent meshes retain back-to-front sorting and individual draw calls.
- Lightmapped meshes retain per-object baked texture/grid validation and bindings.
- Owners with Animation/Animator, line meshes, degenerate-scale objects and invalid
  material packets bypass this batching path.
- Shadows, foliage, terrain, particles, water, decals, skyboxes and editor gizmos
  keep their separate native passes. This change does not claim to instance every
  pass or automatically share animated poses.

The Engine Settings window reports objects and instanced draw calls for the **last mesh
view**, not an aggregate across all editor cameras or a GPU timing measurement.
The default can reduce submissions for repeated compatible meshes, but it is not
a promised FPS increase; benchmark your scene and target driver.

## Backface culling

**Backface culling is enabled by default**. Toggle it in
**Project → Engine Settings**. This project setting saves to `Settings/Rendering.json`,
participates in undo/redo and applies to editor/game views and exported players.
Versions 1–5 default backface culling to enabled; version 6 stores the option.

When enabled, ordinary mesh/terrain draws reject back-facing triangles. Disabling
it draws both sides; it does not create missing geometry, repair normals or change
materials. Dedicated two-sided effects retain their own rendering policy. Skybox
rendering restores the incoming culling state instead of forcing culling back on.
This is independent of frustum culling, occlusion culling and GPU instancing.

## Verification

The renderer/editor/player translation units pass Linux syntax checks. The actual
OpenGL shader compilation, rendered-image equivalence, draw-call reduction and
GPU timings still require graphical verification. Check nonuniform/mirrored
transforms, material overrides, transparent overlap, layer-restricted decals,
lightmapped objects, LODs, animated owners and repeated Play/Stop/project switches.
Toggle instancing to compare the same scene; confirm exported Windows/Linux games
load the saved option and default correctly with older project settings.

See [materials](materials.md), [lighting](lighting.md), and
[manual verification](../docs/manual/code-editor-instancing.md).
