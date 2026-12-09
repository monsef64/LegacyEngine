# Qt editor migration — work in progress

## Isolation

`LegacyEngineQt` is an optional editor target, not a replacement for
`LegacyEngine`. `LEGACY_BUILD_QT_EDITOR` defaults to `OFF`; normal builds do not
look for Qt. Existing release packaging and the ImGui editor/player remain
available. The repository's precompiled dependency requirements are unchanged.

This work is on the current Arena working branch, not a separately created
`legacyengine-qt` branch. **Do not push or merge:** the user explicitly requested
that a later push/merge request be met with a reminder, not executed.

No configuration, compilation, tests, launches or performance measurements have
been performed. Formatting and static review are the only validation so far.
This document is an implementation inventory, not a claim of verified parity.

## Qt-owned OpenGL integration

- `QApplication` owns the window/input/event loop.
- `QOpenGLWidget` owns the desktop OpenGL 3.3 core context and presentation.
- The **production Renderer**, rather than a separate primitive shader renderer,
  is connected using a Qt `getProcAddress` adapter.
- `GraphicsContext::current()` lets GPU caches recognize the Qt context. SDL
  remains the default provider for existing applications. SDL is still a utility
  dependency, but Qt does not create an SDL window or SDL OpenGL context.
- The widget binds `defaultFramebufferObject()` each paint and uses physical
  pixel dimensions for HiDPI rendering.
- `SceneSurface::resize` restores the caller's draw/read framebuffers rather than
  binding framebuffer zero, including on framebuffer-completeness failure.
- Context teardown releases renderer resources while Qt's context is current.
  Renderer generations survive context recreation; built-in handles are rebound
  after recreation/undo rather than aliasing stale model slots.
- Rendering polls pending streams and enabled wind at approximately 30 Hz while
  visible; static completed views do not have a permanent repaint timer.

Production paths for meshes/materials, lights/shadows, skyboxes, terrain/foliage,
wind and editor grid are reached through the shared renderer. This does **not**
mean the corresponding authoring tools or runtime simulation are migrated or
that rendering parity has been tested. Terrain prefab trees use the shared
incremental expansion system.

## Native Qt tools implemented

- Dockable/tabbed Hierarchy, Inspector, Components, Assets and Console panels.
- Separate `LegacyEngineQtPrototype` layout preferences and reset-layout action.
- Hierarchical object display, selection, primitive creation, subtree deletion.
- Name and position/rotation/scale controls; orbit/pan/zoom and bounds-based focus.
- Viewport selection using resident mesh bounds, terrain surface ray intersection,
  and small proxy bounds for non-mesh objects. Generated terrain-tree members are
  not individually selectable; model picking is not per-triangle yet.
- Selected-object bounds overlay and Qt-painted, beveled axis handles: world-axis
  movement/rotation and local-component scaling. W/E/R selects the tool while
  the viewport has focus. Drag handles to edit; Ctrl snaps movement to 0.5 units,
  rotation to 15 degrees and scale factor to 0.1 increments. Escape or losing
  viewport focus cancels the drag. A completed drag becomes one undo entry.
- Ctrl+D duplicates the selected subtree as an unlinked copy, offset one unit
  along world X. The parenting dialog filters cyclic parents and preserves world
  transforms; choosing scene root detaches the object.
- Native `.level` / `.legacy` open, explicit save and save-as via the engine
  serialization/validation code. Scene JSON is written atomically with inline
  editor-camera state; project sidecar settings are not rewritten by this path.
- Unsaved-change marker and discard confirmation on open/close.
- Engine `EditorHistory` undo/redo for scene mutations, including component edits.
- Read-only filesystem browsing. Double-click a scene to open, a model/prefab to
  place, or a material to assign it to the selected mesh. Establish the asset
  root by opening a scene first. Model containers create material-bearing child
  mesh entities; source assets are not changed.
- A native component-properties form with checkboxes, numeric controls, text,
  nested/vector groups and an Advanced JSON fallback. Validated Apply/Add/Remove for
  MeshRenderer, Skybox, ObjectLayer/Tag, Raycast, Animation/Animator, Camera, Collider, RigidBody, directional/point/spot lights, AudioSource/Listener,
  ObjectActivity, CharacterController, FPSCamera, ParticleSystem, Laser,
  LightShafts, CameraEffects, Fog, CloudSystem, Vehicle, NavMeshAgent/Obstacle,
  Recoil, Timer, Wind and Decal.

- A Levels dock lists the project registry without preloading scenes, opens the
  selected level through the document-open path, creates empty levels without
  replacing the current scene, and changes the persisted start level only after
  confirmation.
- Known asset-path properties offer a file picker confined to the asset root.
  Wind controls reuse the engine's shared ranges. Oversized/nested data remains
  available through Advanced JSON rather than constructing unlimited widgets.

The component panel decodes only an isolated single-entity component
validation document, then replaces that component in the live world. It does
not reload the open level. It is a transitional property editor, not a substitute
for specialized visual authoring tools. Components containing external entity
references are deliberately not exposed through that adapter. JSON drafts are
not applied until Apply, and are discarded on selection changes.

Opening a `.legacy` file follows the project registry start level when one is
available; projects without registered levels open their embedded document.
Opening a `.level` directly does not change the persisted start level. Save-as preserves a relative reference to the current asset root; it
is not a project copy/export operation. Terrain brush editing is not exposed, so
this path does not save terrain sidecars. Camera navigation alone does not mark
the document dirty; the current camera is included on an explicit save.

## Opt-in dependency configuration

Use Qt **6.4+** Widgets, OpenGL and OpenGLWidgets with a matching compiler/ABI.
Point CMake at an externally installed SDK using `CMAKE_PREFIX_PATH` or `Qt6_DIR`,
then enable `LEGACY_BUILD_QT_EDITOR=ON` in a separate build directory. The target
is `LegacyEngineQt`. Engine shader/data files are copied beside this target.

Do not disable `PRECOMPILED_LIBS` as a workaround. No Qt SDK download or production release packaging is added; the Linux test
workflow deploys the runner-installed Qt runtime into its own artifact. The Qt 6 target is not part of the Windows 7
build. Review Qt deployment, platform plugins and licensing before distribution.

## Remaining migration work — not complete

- Production application lifecycle, project launcher and broader project management,
  render settings and robust project-wide dirty tracking.
- Per-triangle model picking, rotation-ring/plane/free-transform gizmos,
  multiselect, copy/paste and specialized Inspector widgets.
- Terrain painting/sculpting/edge tools, river editing and foliage authoring.
- Material/model/texture/skybox viewers and import/conversion controls.
- Animation timeline/controller graph, script editor/debugging and runtime tools.
- Physics/audio/scripting simulation and Play/Pause/Stop; component settings are
  editable but their runtime systems are not orchestrated by the Qt shell yet.
- Navigation, lightmap and occlusion bake windows; asset Trash/rename/conflict UI;
  native Qt export UI and its worker lifecycle.
- Runtime camera post-effect selection, animation/particle simulation and
  comprehensive context-recreation/driver validation.
- Full Aero styling, Qt deployment packages, accessibility/keyboard audits and
  performance comparisons against the existing ImGui editor.

Keep shipping targets intact until these items are migrated and validated.

## Qt viewport interaction

Left click selects; Alt+left drag orbits; middle/right drag pans; the wheel zooms.
F focuses the current selection. Drag an axis handle to manipulate the selected
object. Axis handles pointing almost directly at the camera are hidden to avoid
unstable drags. The initial scale gizmo does not flip signs or scale through zero;
negative scales remain editable in the Inspector. Handle overlays are painted in
Qt logical pixels and project against the same camera/aspect as the GL scene.
Component-property JSON drafts are not reloaded during a transform drag.

## Linux Qt test package

The `linux-qt.yml` workflow builds and packages the optional editor separately
from shipping releases. Its archive includes Qt runtime libraries, X11 and
Wayland plugins, and their non-driver shared-library dependencies. Run the
`LegacyEngineQt` launcher after extracting the entire archive; a system Qt
installation is not required. Keep `lib/`, `plugins/`, `qt.conf`, and `data/`
beside the executables. Runtime copyright notices and common license texts are
included under `data/license/linux-runtime/`.

The bundle deliberately excludes glibc and the host graphics-driver stack. It
still requires a compatible Linux x86_64 system (Ubuntu 24.04 or newer is the
supported CI baseline), a desktop session, and OpenGL 3.3 core support. It is not
an all-distribution static binary or an AppImage. CI checks ELF dependencies and bundle-local Qt resolution, extracts the archive
into a relocated path containing spaces, and launches `--smoke-check` under Xvfb
with software OpenGL. This opt-in check exercises framebuffer readback, hierarchy
selection, native transform editing, undo/redo, scene save/load, and context
recreation by moving the viewport between top-level windows. It exits nonzero
on failure or timeout and uses a temporary scene/settings directory. It does not
validate real GPU drivers, Wayland sessions, interactive gizmo accuracy, or all
component/asset workflows; those still require manual validation.
