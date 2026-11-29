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

- New project: GPU instancing and Backface culling are checked.
- Load Rendering.json versions 1–5: culling defaults on; version 5 preserves its
  authored GPU-instancing option. Save produces version 6 with both bool values.
- Toggle each independently, undo/redo, save/reopen, switch projects, enter/exit
  Play and export Linux/Windows. Confirm each setting is retained independently.
- View a single-sided plane from behind, with and without a Skybox. Culling off
  should reveal the back face; culling on should hide it. Check Scene and Game,
  external Game window, prefab preview, terrain and ordinary transparent meshes.
- Compare instancing on/off on repeated compatible opaque objects and inspect the
  last-view draw counters. Check mirrored winding and shadow appearance.
- Check particles, foliage, water, skyboxes and decals: special two-sided passes
  retain their own policies and restore GL state for later ordinary draws.

Luau backend replacement is a separate pending migration; these changes do not
remove Luau or claim Lua/Luau compatibility.
