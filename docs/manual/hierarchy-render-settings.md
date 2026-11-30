# Manual verification: hierarchy clipping and Engine Settings

No automated tests are added or run. Linux translation-unit syntax checks do not
verify actual desktop scrolling/input or OpenGL rendering.

## Hierarchy

- Open a scene with thousands of root objects and multiple nested subtrees.
- Scroll top/middle/bottom: no missing/overlapping rows, jumping scroll extent or
  changing row height. Compare CPU frame cost with the previous build.
- Expand/collapse parents; search for a deep descendant and clear search. Confirm
  ancestor inclusion, restored collapsed state and the existing depth limit.
- Select a row, scroll far away and Shift-select another. Confirm the entire
  logical range is selected, including offscreen rows. Repeat with Ctrl selection.
- Open a context menu and scroll; drag a row while scrolling beyond its original
  viewport. Confirm pinned menu/source rows and drop/unparent targets still work.
- Duplicate/delete/reparent selected forests; rename by double-click/F2; undo/redo.
  Confirm stable IDs, selection and hierarchy structure.

## Project > Engine Settings

- GPU instancing is checked in Editor Settings by default, persists per user and
  survives project switches; changing it must not dirty project rendering settings.
- Backface culling remains in Project / Engine Settings. New Rendering.json uses
  version 7 and contains no gpuInstancing property. Versions 1–6 still load; any old
  gpuInstancing value is ignored. Exported players retain automatic batching.
- Compare instancing on/off on repeated compatible opaque objects and inspect the
  last-view draw counters. Check mirrored winding and shadow appearance.
- Check particles, foliage, water, skyboxes and decals: special two-sided passes
  retain their own policies and restore GL state for later ordinary draws.

Luau backend replacement is a separate pending migration; these changes do not
remove Luau or claim Lua/Luau compatibility.

## Prefab popup colors

Right-click a blue prefab root/member and an inactive object. Context menu text,
hover, disabled actions and submenus must use normal theme colors; closing the
menu must leave the Hierarchy row's blue/disabled tint unchanged. Check dark and
light themes, multi-selection and drag/drop preview. The row tint is explicitly
popped before opening the popup and restored only for the icon/name draw.
Graphical verification remains pending.

Backface-culling desktop follow-up: toggle, undo/redo, save/reopen, switch projects,
Play/Stop and export Linux/Windows. A single-sided plane viewed from behind should
be hidden with culling on and visible with it off. Check Scene/Game/detached Game,
skybox, prefab preview, terrain and transparent meshes independently from instancing.
