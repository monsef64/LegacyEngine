# Terrain: manual verification

CPU validation covers corner geometry, old edge-format migration, terrain picking/sampling, and sculpting on the extended perimeter. The remaining visual, physics, and platform checks below are manual.

## Workflow

1. Create > Terrain, or Add Component > Terrain on an object with a Transform.
2. Select the object and open **Terrain tools** from its Inspector. Enable **Scene brush**.
3. Left-drag in Scene using Raise, Lower, Smooth, Flatten or Paint. Brush radius,
   strength and falloff control the stroke. Flatten uses the entered local height;
   Paint blends toward the selected layer (0–3). Alt navigation/right-drag still
   control the editor camera. Disable the brush to select/transform terrain. Four
   cyan corner points and four amber edge-center points are click-to-add handles:
   a corner adds a flat 128×128 tile diagonally outward, while an edge-center point
   adds one beside that side. Added tiles use default terrain settings and align at
   the clicked corner/edge-center anchor; the new tile is selected for editing.
   These handles do not move the existing terrain. Raise/Lower preserve their full
   gradual height change at the cursor after resizing or when sculpting an older
   corner-adjusted terrain, even if sample spacing is wider than the brush radius.
   Other brushes still map stretched-cell fallback edits to a sample on the hit
   triangle.
4. Configure four material layers with `.mat` assets, or direct albedo/normal-map
   images. Each layer has tint, tiling and normal strength. When a material is
   selected, its albedo, normal map, color, strength and X/Y tiling are used;
   layer tint, strength and tiling multiply those material values. Terrain is
   opaque: transparent/reflection material shader modes are not applied.
   Stochastic triangular-lattice sampling rotates/translates and blends texture
   samples with explicit mip gradients to break obvious repetition.
5. Import an 8/16-bit heightmap image from Assets. Height range and offset map
   normalized pixel values into local heights; the image is bilinearly resampled.
   Limits: 4096² source pixels/64 MiB, 65²/129²/257² terrain samples, 1–10000m size,
   ±10000m elevation. New Flat replaces the current terrain grid.
6. Save the terrain explicitly, or save the project, level or prefab. New assets
   go to `Assets/Terrains/Terrain-N.terrain`. They contain all heights, normalized
   four-channel paint weights, layer references and settings in uncompressed JSON.
   Older `TERZ0001` CBOR/Zstandard terrain assets remain readable. Scenes reference the asset, not embedded height arrays.
7. Terrain-editor tool selections, brush/height/import/resize parameters and
   foliage placement controls persist in the main project document and contribute
   to its dirty state. They are not stored in `Settings/ProjectSettings.json`.

Brush units and height are terrain-local; use unit Transform scale for metre-based
editing. This is a single-valued heightfield: cliffs can be steep, but overhangs,
vertical walls and caves require separate meshes.

## Shadows, baking and brush preview

- Terrain shares the mesh surface-lighting code for directional/point/spot lights,
  cascaded/PCF shadows and cookies. It also casts full-resolution terrain shadows
  (without render skirts). Depth geometry is cached separately, with a bounded
  32-terrain cache, and rebuilt for sculpt/import/undo rather than paint edits.
- For baked lighting, mark the terrain Transform **Static**, use **Static** lights,
  and open **Windows > Lighting**. Bake as usual, then save the project/level.
  Terrain contributes its exact triangles to the bake BVH and receives a planar
  256²/512²/1024² atlas according to the existing quality setting. Atlases encode
  **baked direct irradiance with softened shadows**, not new GI bounces. Dynamic
  occluders remain active on baked terrain. The existing combined-RGB overlapping
  static-light masking limitation also applies to terrain.
- The atlas reference is saved inside `.terrain`; legacy terrain assets default
  to no atlas and no normal maps. Bake assignment/clearing participates in undo.
  **Clear terrain bake** is available in Terrain tools; Lighting's clear-level
  command clears mesh and terrain assignments together. As with mesh bakes,
  lighting is an authored snapshot: rebake after sculpting or moving terrain.
- Enable Scene brush and hover the terrain to see a gold radius ring following
  its surface, a center cross and a half-strength falloff guide. This is a clipped
  editor overlay, not a game effect or a depth-tested decal. Alt/right-drag camera
  navigation hides it. Nonuniform scale transforms the local brush into an ellipse.
- Normal maps follow the same stochastic tile offsets/rotations as albedo. Their
  tangent XY vectors are counter-rotated before blending so rotated tiles do not
  rotate the apparent light direction. Existing lightmaps are nondirectional:
  normal-map detail responds to realtime lights, not a baked directional field.

## Checks

- With the Scene brush disabled, click each of the four cyan corners and four
  amber edge centers. Verify that each adds one flat 128×128 tile at the diagonal
  or side indicated by the handle, with default terrain data and the new tile
  selected. Dragging a handle must not move the existing terrain. Undo/redo each
  addition, then save/reopen and verify the added tiles persist.
- Make hills and valleys; smooth a ridge; flatten to a known height. Check all
  four paint layers and brush controls, including strokes at grid/chunk edges.
  On a resized or previously corner-adjusted terrain, use a small Raise and Paint
  brush in stretched cells; both strokes must change terrain data. Raise at a known
  point and verify its height changes by the configured strength times the frame
  delta, starting from the current height. Repeat after resizing until grid spacing
  is wider than the brush radius.
- Release each stroke, undo and redo. Each drag should be one history step.
  Undo/redo imports, flat replacement and material edits. Save again after undo
  to persist the restored data; history does not undo filesystem writes.
- Import grayscale 8/16-bit heightmaps, a nonsquare image, invalid files and an
  oversized file. Verify clear errors and no destructive replacement on failure.
- Save/reopen a project, switch saved levels, and save/spawn a terrain prefab.
  Verify heights, paints and layer paths survive. Check legacy projects still load.
- Duplicate a terrain and edit only one: in-memory copy-on-write must preserve the
  other. Project/level saving forks conflicting snapshots sharing one asset path
  into separate files. Explicit Save Terrain writes the displayed asset path.
- Drop a dynamic body/character onto hills and valleys. Collision is full-resolution,
  static triangle mesh, independent of render LOD. It rebuilds on stroke release,
  import, replacement and undo/redo, not on every brush frame or paint-only edits.
- Move/rotate/scale the object; compare visible surface and collision. Terrain
  collision is automatic; do not add a separate Collider or dynamic RigidBody.
- Move the camera near/far and outside the frustum. Check chunk LOD transitions,
  skirt coverage and edited chunk normals. Four LODs use 32-cell chunks and a
  bounded 256-chunk GPU cache; exceptionally large multi-terrain scenes can exceed
  that visible-chunk budget. Check FPS/memory manually.
- Enable the brush without clicking; change radius/falloff and check the two rings
  on slopes, near terrain edges and under rotated/nonuniformly scaled transforms.
  Navigate with Alt/right-drag and confirm no unwanted strokes or stuck preview.
- Assign a bumped `.mat`, paint several layers, and check normal strength 0/1/4.
  Use a strongly directional normal texture and move a light: stochastic rotations
  must preserve correct tangent-space lighting. Save/reopen and undo layer edits.
- Place a mesh over terrain and terrain hills beside mesh receivers. Check cast and
  received shadows for directional (including cascades), point and spot lights.
- Bake a static terrain under static lights and mesh occluders; compare soft shadow
  placement, then move a dynamic occluder. Check mixed baked + dynamic lights for
  double-lighting, LOD-independent atlas alignment, save/reopen and assignment undo.
  Clear terrain/level assignments and verify realtime lighting resumes.
- View a tiled material across a large flat region: repetition should be reduced.
  Check mip stability in motion and oblique views. Inspect logs for terrain shader
  compile/link errors on the Windows OpenGL driver.

Linux compilation does not validate GLSL, Windows/MinGW execution or these visual
and physics checks. Existing manual performance/particle guides remain applicable.

## Built-in brush shape grid

Terrain tools includes 15 procedurally generated brush masks with grayscale
thumbnails: Soft round, Hard round, Bell, Plateau, Cone, Square, Diamond,
Horizontal ridge, Vertical ridge, Diagonal ridge, Ring, Twin peaks, Crater rim,
Rocky and Dunes. The responsive grid displays up to five columns and scrolls
vertically in narrow panels. Click a thumbnail to select it; gold outlines mark
the selection and hovering shows its name. Radius, strength and falloff still
apply, and every shape works with Raise, Lower, Smooth, Flatten and Paint.
Crater rim is a positive ring mask: use Lower separately for a depressed center.
These are built-in mathematical masks, not external image dependencies or random
per-stroke assets. Soft round is the default and retains the previous brush feel.
The outer Scene ring shows the radius of every mask; the inner half-strength
circle is shown only for Soft round, where that circular guide is accurate.

Manual checks (no automated tests added/run):
- Select each of the 15 thumbnails, sculpt on a sufficiently dense terrain and
  check the distinct footprint. A brush smaller than the grid spacing cannot
  express detailed shapes; increase radius or terrain resolution.
- Compare horizontal, vertical and diagonal ridges; paint with Ring, Rocky and
  Dunes. Check smoothing and flattening respect the chosen mask rather than a
  plain circle. Hold the brush stationary and confirm deterministic results.
- Resize Terrain tools to narrow and wide layouts; scroll to reach all brushes,
  verify selected borders/tooltips, and confirm clicking thumbnails doesn't sculpt.
- Undo/redo one stroke with each tool and verify collision updates on release.
  Brush selection is an editor session setting; authored heights/paint are saved
  in the terrain asset as before.

## Current scripting scope

For current scripting checks, use [Luau verification](luau.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
