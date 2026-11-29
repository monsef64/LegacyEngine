# Current features
- Dockable Scene, Game, Hierarchy, Inspector, Assets and read-only Console panels.
- Empty GameObjects, cube/sphere/capsule/cone primitives, cameras and audio sources.
- Transform gizmos and labeled X/Y/Z fields; Inspector rotation is limited to ±360°.
- Physics colliders and rigid bodies, parenting, duplication, clipboard, Undo/Redo.
- Play, Pause/Resume and Stop with restoration of the edit-time scene.
- Hierarchy search, object icons and a nonmovable level root that supports renaming.
- Dynamic directional, point and spot lights with bounded shadow maps and PCF filtering.
- Camera projection, tracking/following, shake and screen/world conversion APIs.
- AudioSource and AudioListener, WAV/MP3 playback, looping, pitch, volume, pan,
  Spatial Blend, range attenuation, fades and one-shots.
- Project-owned Assets with folder browsing, file import/rename/trash, drag-and-drop
  asset/reference assignment and listener-independent audio previews.
- AngelScript (.as) assets, per-object modules, lifecycle callbacks, transforms and named input.
- Three-slot named keyboard/mouse/gamepad-button mappings, raw input APIs and cursor controls.
- Structured JSON projects, separate settings files and ImGui Save/Open dialogs.

- Project-owned Diffuse/Diffuse Bumped material assets and six-face/HDR skyboxes.
- Debug menu with FPS display and collider wireframes in the Game view.

## Editor and scripting additions

- Settings Undo/Redo in Edit mode, with Console logging.
- Play focuses Game, with an optional separate native Game window.
- Compact transform toolbar and icon-only asset actions; folders sort before files.
- Material sphere thumbnails and enlarged hover previews.
- GameObject activity inherited through parenting, saved with levels.
- Compiler/runtime errors reported per AngelScript attachment; callback watchdog.
- [Complete offline scripting reference](scripting-reference.md) with signatures,
  examples and documented scope/limits.
- [Gameplay scripting services](gameplay-scripting.md): contacts/mouse/playback,
  tasks/waits/events, scene/prefabs/physics, Inspector overrides, levels and saves.

See [editor controls](editor.md#settings-history-and-play-destination),
[AngelScript setup](scripting.md).

### Transform and hierarchy editing

The Scene move/rotate/scale toolbar includes a **World / Local** axis switch.
Child Transform fields in the Inspector are **parent-local** position, rotation
and scale; a child at local `(0, 0, 0)` sits at its parent's origin. Reparenting
preserves world pose. Runtime ECS, physics and AngelScript Transform values remain
world-space. Zero parent scale collapses that local axis (inverse conversion uses
zero rather than dividing by zero). Component sections use accented headers;
inactive Hierarchy rows are gray but remain selectable and editable. The Hierarchy
search has an `x` clear button.

Deleting a parent GameObject deletes its entire subtree, including inactive children.
Unparent children first to preserve them; editor Undo restores the deleted hierarchy.

- Foldable, multi-select Hierarchy with group delete/reparent and blank-space unparent drops.
- Hard/Soft project shadow filtering, independent of CSM/single-map mode and resolution.
- Native upright capsule CharacterController and FPSCamera components, creation menus,
  persisted configuration, direction helpers and a [first-person example](first-person.md).

- Attach .as assets through Inspector or the Assets context menu; reorder native component headers.
- Folder-aware, type-filtered asset slot popup menus.
- RigidBody damping/kinematic and force/impulse APIs, RGB color names, Collider triggers.
- Line/fan/sphere queries with multiple hits and project-owned layer masks.

- [TPS Camera and skybox environment lighting](third-person-and-environment.md):
  third-person orbit/zoom/shoulder/smoothing with sphere-sweep obstruction checks,
  optional sky-colored ambient illumination, steering rollover assist,
  terrain/mesh Scene picking and nearby object creation.


## Authoring and repeated-mesh rendering

- [Integrated Editor](editor.md#code-editor-preference) is the default script editor;
  choose Code or Zed instead. Native syntax editing, API suggestions and real
  compile-only buffer diagnostics do not expose runtime eval.
- [GPU instancing](rendering.md) is enabled by default for compatible opaque mesh
  batches, with per-object visibility/LOD and safe fallback for separate passes.
