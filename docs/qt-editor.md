# Qt editor migration — work in progress

## Isolation

`LegacyEngineQt` is an optional editor target, not a replacement for
`LegacyEngine`. `LEGACY_BUILD_QT_EDITOR` defaults to `OFF`; normal builds do not
look for Qt. Existing release packaging and the ImGui editor/player remain
available. The repository's precompiled dependency requirements are unchanged.

The supported desktop platforms are Linux and Windows. macOS is not a supported
build or deployment target; CMake rejects Darwin configurations.

This work remains on the current Arena working branch. Qt CI previously built
and packaged successfully, and an explicitly authorized software-OpenGL smoke
run passed before the latest project-management changes. Those latest changes
have formatting/static review only: no new configuration, compilation, runtime
launches or smoke checks have been performed. Smoke checks require explicit
user authorization and are gated off for ordinary push/PR builds.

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
that rendering parity has been tested. Edit-time Scene and Game views now receive
render-only studio key/fill lights when no authored lights are visible to that
view; Play is unchanged. Terrain prefab trees use the shared incremental
expansion system.

## Native Qt tools implemented

- Dockable/tabbed Hierarchy, Inspector, Assets and Console panels. The Inspector
  keeps object name and Transform above all attached component foldouts in one
  Unity-style stack, with **Add Component** below them; Terrain remains a separate
  Inspector tab.
- The Scene toolbar uses dedicated Move, Rotate and Scale glyphs, with keyboard
  hints in their tooltips and accessible names on the buttons.
- Separate `LegacyEngineQtPrototype` layout preferences and reset-layout action.
- Hierarchical object display, selection, primitive creation, subtree deletion.
- Name and position/rotation/scale controls; orbit/pan/zoom and bounds-based focus.
- Viewport selection uses the shared two-sided triangle ray picker for primitive
  and model geometry, exact terrain surface intersection, and small proxy bounds
  only for non-surface objects. Generated terrain-tree members are not individually
  selectable. Qt supplies its 2-unit primitive plane size rather than the ImGui
  viewport's 16-unit plane. See picking limitations below.
- Selected-object bounds overlay and Qt-painted beveled handles: world-axis and
  plane/view-plane movement, world/view rotation rings, local-axis and uniform
  scaling. W/E/R selects the tool while the viewport has focus; the toolbar uses
  matching Move/Rotate/Scale icons. Drag handles to edit; Ctrl snaps movement to 0.5 units,
  rotation to 15 degrees and scale factor to 0.1 increments. Escape or losing
  viewport focus cancels the drag. A completed drag becomes one undo entry.
- Ctrl+D duplicates the selected forest as unlinked copies in place. Copy/Paste
  remaps links across the complete forest. The parenting dialog filters parents
  valid for every selected root and preserves world poses; scene root detaches
  the selected roots.
- Native `.level` / `.legacy` open, explicit save and save-as via the engine
  serialization/validation code. Scene JSON is written atomically with inline
  editor-camera state; project sidecar settings are not rewritten by this path.
- Unsaved-change marker and Save/Discard/Cancel confirmation on document changes/close.
- Engine `EditorHistory` undo/redo for scene mutations, including component edits.
- Read-only filesystem browsing. Double-click a scene to open, a model/prefab to
  place, or a material to assign it to the selected mesh. Establish the asset
  root by opening a scene first. Model containers create material-bearing child
  mesh entities; source assets are not changed.
- A native Inspector stack shows every attached supported component in its own
  stacked/foldout section, each with checkboxes, numeric controls, text and
  nested/vector groups. **Add Component** is below the sections; Apply and Remove
  live inside the relevant section. There is no raw Advanced JSON editor;
  unsupported or oversized values remain preserved but read-only. Supported
  component forms cover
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
  preserved in the draft instead of constructing unlimited widgets or exposing
  a raw JSON editing escape hatch.

Each component foldout decodes only an isolated single-entity validation
document, then replaces that component in the live world; it does not reload
the open level. The Inspector presents attached supported components together while
keeping each draft independent. Camera, TPSCamera, BoneAttachment and Luau entity
references use generation-safe selectors. Component drafts are not applied until
Apply. Object/component changes prompt before discarding unapplied drafts, and
ordinary refreshes of the same object preserve them.
Save, document switches, close, undo/redo, deletion, duplication and asset
placement also resolve pending drafts first. Cancel returns to the draft so it
can be applied; Discard explicitly abandons it.

Opening a `.legacy` file follows the project registry start level when one is
available; projects without registered levels open their embedded document.
Opening a `.level` directly does not change the persisted start level. Save-as
preserves a relative reference to the current asset root; it is not a project
copy/export operation. Terrain sculpting, painting and foliage tools are exposed
in the Terrain dock. Scene save does not copy project assets or implicitly write
`.terrain` sidecars; save terrain assets explicitly from the dock. Camera
navigation marks the document dirty because its state is persisted with the
scene.

## Opt-in dependency configuration

Use Qt **6.4+** Widgets, OpenGL and OpenGLWidgets with a matching compiler/ABI.
Point CMake at an externally installed SDK using `CMAKE_PREFIX_PATH` or `Qt6_DIR`,
then enable `LEGACY_BUILD_QT_EDITOR=ON` in a separate build directory. The target
is `LegacyEngineQt`. Engine shader/data files are copied beside this target.

Do not disable `PRECOMPILED_LIBS` as a workaround. No Qt SDK download step is added to any workflow: the Linux and
Windows test workflows use the Qt 6 packages installed on their runners and deploy that runtime into their own artifacts.
The Qt 6 target is not part of the Windows 7 build and is not a production release package. Review Qt deployment, platform
plugins and licensing before distribution.

## Remaining migration work — not complete

- Production release/default-editor integration: the Qt editor is still the
  opt-in `LEGACY_BUILD_QT_EDITOR` target beside the ImGui editor, which stays
  the default until the release integration lands.
- Full interactive viewport/driver validation across GPUs, context recreation
  and remote desktops.
- Production Qt deployment for the supported Linux and Windows platforms.
- Accessibility with real screen readers on Linux and Windows. The smoke check
  audits control names, and keyboard access is described under [Reference
  layout](#reference-layout); NVDA and Orca have not been run.
- Performance comparisons against the ImGui editor.

Keep shipping targets intact until these items are migrated and validated.

## Qt viewport interaction

Left click selects; Alt+left drag orbits around the current target; right-drag
free-looks in place while keeping the camera eye fixed; middle-drag pans; the
wheel zooms. F focuses the current selection. Drag an axis handle to manipulate
the selected object. Linear gizmo axes keep a visible minimum screen length even
when nearly edge-on, and larger hover-aware hit targets make axes, plane handles,
rotation rings and centers easier to grab. The initial scale gizmo does not flip
signs or scale through zero; negative scales remain editable in the Inspector.
Handle overlays are painted in Qt logical pixels and project against the same
camera/aspect as the GL scene. Component-property drafts are not reloaded during
a transform drag.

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
into a relocated path containing spaces, and, only when explicitly enabled on a manual workflow dispatch, launches
`--smoke-check` under Xvfb
with software OpenGL. This opt-in check exercises framebuffer readback, hierarchy
selection, native transform editing, undo/redo, scene save/load, context
recreation by moving the viewport between top-level windows, the window
arrangement at four window sizes, a moved divider with the Reset layout command, the
Project search and the Game tab. It ends by listing the controls a screen reader cannot name,
without failing on them. It exits nonzero on failure or timeout and uses a temporary scene/settings directory. It does not
validate real GPU drivers, Wayland sessions, interactive gizmo accuracy, or all
component/asset workflows; those still require manual validation.

## Windows Qt test package

The `windows-qt.yml` workflow does the same on `windows-latest` with the MinGW-w64
UCRT64 toolchain of the shipping Windows build and MSYS2's Qt 6 base package.
It compiles `LegacyEngineQt`, `LegacyPlayer` and `LegacyScriptCheck`, then
`tools/ci/package_windows_qt.sh` strips the executables and copies `data/` and
the documentation. `tools/ci/bundle_windows_qt.py` runs `windeployqt` on the
editor and resolves every remaining non-system dependency of the executables
and the deployed Qt plugins with `ldd`; the MinGW runtime is bundled that way and
Windows system DLLs never are. The license files of every bundled package are
collected under `data/license/windows-runtime/`. The `windows-qt-package`
artifact is a zip to extract and run (`LegacyEngineQt.exe`); it needs 64-bit
Windows 10 or newer and OpenGL 3.3. CI checks for unresolved imports; it does
not launch the editor.

## Native Qt project management

The startup Projects dialog and File menu offer new/open projects and a capped
12-entry recent-project list stored with Qt settings. Missing recent entries are
marked unavailable and can be cleared. Continue in editor keeps the current
untitled/open document. New project uses the shared safe-name/atomic directory
creation helper, writes a `.legacy` document and camera sidecar, creates an empty
`Main` level and start registry, then opens it through staged document loading.
It never overwrites an existing project folder. Document switches and close offer
Save/Discard/Cancel; canceling or failing Save does not proceed with the switch.

The window tracks the opened project separately from its active level. File →
Project rendering settings edits the engine's `Settings/Rendering.json` schema
with explicit Save/Cancel. Shadows feed the Qt viewport, while texture quality,
compression and animation-throttling use the engine globals. Game VSync remains
a player preference; Qt does not call SDL's context/swap-interval APIs. Settings
are saved separately and are not scene undo operations. Invalid settings are
reported rather than silently overwritten through the dialog.

This is an incremental project-management port, not full settings parity:
specialized authoring sidecars still need their own workflows/dirty tracking
when their tools are migrated. No separate physics-settings file is
invented: the shared layer collision matrix is available, while runtime physics
and component-specific authoring remain in their respective migration steps.
Smoke checks are disabled for push/PR builds and default off for manual runs.
Do not enable them without explicit user authorization.

### Layers, tags and component-draft protection

File → Project layers and collisions edits the 32 fixed layer indices and a
symmetric collision matrix. Default is read-only; duplicate/oversized names are
rejected. File → Project tags edits custom tags with shared validation and limits.
Each registry uses its own Save/Cancel dialog and atomic JSON write; live globals
change only after saving succeeds. Merely opening/canceling the dialog does not
change the registry. Renaming/removing a tag does not rewrite object assignments;
layer-index changes intentionally affect objects using that index. Both settings
are loaded when opening a document. Invalid files are reported, not silently
replaced by the settings dialogs.

Native component forms track pending drafts. They survive same-object
Inspector refreshes, and operations that would lose/overwrite a draft require
explicit Discard or Cancel. Draft edits remain separate from committed scene
undo/dirty state until Apply. These workflows have had static inspection only;
no new builds, runtime runs or smoke checks were performed for this batch.

### Native input-binding settings

File → Project input bindings offers action add/rename/remove and three
alternative binding slots. Double-click a binding cell to choose an SDL keyboard
scancode, mouse button or gamepad button; select Unassigned or Clear selected
binding to clear a slot. Choices are edited with native Qt delegates created
only while editing a cell. This is a choice-based editor, not live key/gamepad
capture, and it does not activate Play-mode input or create an SDL window.

Both editors now share the non-UI `project/input_settings_io.hpp` codec. It
reads version 1/2 `Settings/InputSettings.json` and the legacy `.legacy-input`
fallback, and writes version 2 atomically on explicit Save. Cancel writes nothing;
malformed existing files are reported and cannot be overwritten through the
dialog. Limits remain 256 actions, three valid binding codes per action,
128-byte action names, and a 64 KiB settings file. Duplicate/empty names are
rejected. Changes are separate from scene undo history. No builds or runtime/
smoke checks were run for this implementation batch.

### Project-management completion inventory (implementation, not runtime certification)

The Qt project shell now implements the existing editor's project-level workflow:

- Projects launcher, New/Open/Recent, Close Project, separate active-project and
  active-level identity, and Save/Discard/Cancel guards.
- Save active scene, Save Project + active scene, and Save Project Copy As into a
  newly owned directory. Copy preserves the source project, copies project files
  and settings (excluding Backups), captures current scene edits, rejects nested
  destinations/symlinks, and switches to the copy after successful creation.
  Ordinary scene Save As remains a scene operation referencing its asset root.
- Saves inside `Assets/Levels` use the shared level registry save path, including
  terrain sidecar flushing, without changing the persisted start level. The
  Levels dock provides creation, opening and explicit start-level changes.
- Project backup uses the shared streamed ZIP backup implementation. Fix Project
  requires confirmation, saves current edits, makes a full backup, then invokes
  shared validated scene/prefab repair with per-file pre-fix backups. Failures
  are reported; scene Undo does not roll back filesystem maintenance.
- Rendering, layer/collision, tag, input-binding and Discord RPC settings have
  native explicit-save dialogs. Discord settings are authored for the player;
  no Discord connection or Qt Play integration is started by this UI.
- Editor preferences use Qt application settings: complete built-in light and
  dark palettes plus system style, as well as imported custom themes. Both
  palettes style the editor panels, menus, inputs, lists, tables, buttons,
  checkboxes, scrollbars, toolbars and dock tabs;
  autosave interval, GPU instancing, grid plane/cells/spacing/position/color,
  scroll zoom speed, transform-handle visibility/size/opacity and component
  gizmo-icon visibility (level and Game view), size and opacity, always-show
  colliders and raycast line thickness. The viewport consumes these preferences. ImGui style objects/custom TOML themes and
  SDL-specific window preferences are not portable Qt preferences.
- Dirty comparisons include scene content, preserved source and editor camera;
  switching/closing recomputes state immediately. Autosave only updates an
  existing scene, skips modal dialogs, active drags and unapplied component
  drafts, and logs failures without modal prompts. A zero interval disables it.

These project-management features are implemented locally, but have not been
compiled or exercised since the last authorized run. This inventory does not
claim the entire Qt migration is complete. Component icon/collider/raycast
visual settings, custom theme translation, Play, script-editor integration and
asset/terrain/animation sidecar save guards belong to their corresponding
remaining tool migrations, not nonexistent project-setting files.

## Viewport parity — triangle picking and subtree clipboard

The Qt viewport now reuses `ScenePicking::pick` for primitives/models and terrain.
Its mesh cache keys include the primitive plane dimension, so different editor
hosts cannot accidentally share mismatched plane geometry. Box proxies no longer
win clicks in the empty area of a model's bounding box. Missing/invalid models
remain selectable in the Hierarchy rather than silently using an inaccurate
surface box. Picking uses CPU source geometry: it is two-sided, does not evaluate
material alpha cutouts, and does not follow animated/skinned/wind vertex
deformation. Full visible-pixel picking is not claimed.

Edit → Copy/Paste object subtree uses the existing editor's hierarchy clipboard,
extracted into `editor/object_clipboard.hpp` without ImGui dependencies. Ctrl+C/V
are scoped to the Hierarchy and viewport, leaving native text/JSON copy/paste
alone. Clipboard data is an owned detached World, not a live source entity.
Descendant links and supported entity references are remapped by the shared
copy helpers, transient terrain-tree members are excluded, and pasted roots get
the engine's collision-free copy names. Paste records an ordinary undoable scene
edit and focuses the result. Copy failure keeps the prior clipboard; paste
failure restores the pre-paste World. Scene object limits are checked before
allocation. Clipboard contents clear when the asset root changes or the project
closes; cross-project/OS clipboard transfer is not implemented. Authored asset
references (including terrain asset data) retain the engine's existing shared
asset semantics rather than duplicating source files.

This batch has formatting and static inspection only. Remaining viewport work
includes interactive/driver validation. The later arcball/math validation pass
below does not certify full GUI behavior.

### Rotation rings, plane/free movement and uniform scale

- **Move (W):** axis lines constrain movement to a world axis. Translucent square
  handles move within XY/XZ/YZ. The center square moves in the camera-facing
  plane frozen at drag start. Ctrl snaps plane coordinates to 0.5 units; travel
  limits preserve the requested plane rather than clamping axes independently.
- **Rotate (E):** colored rings rotate about the selected World/Local axes; the outer neutral ring
  rotates about the view direction. Rotation comes from ray/plane intersections
  and an accumulated signed angle (allowing turns across the angle seam), not
  the old projected-axis linear approximation. Ctrl snaps to 15 degrees. Nearly
  edge-on planes and rings crossing the clipping boundary are hidden rather than
  accepting unstable drags. The inner disk now supplies free arcball rotation.
- **Scale (R):** axis handles scale along the chosen World/Local basis; the center
  square scales uniformly. World/nonaligned scaling uses the TRS convention below. Ctrl snaps the scale factor to 0.1 increments. Uniform
  scaling preserves component ratios and authored signs, including at the size
  limit; handles do not cross through zero.

Handle hit geometry is rebuilt from the current camera at mouse press. Each
preview restores captured subtree transforms and Parent caches before applying
its new delta, avoiding cumulative descendant drift. Escape, focus loss, tool
changes and context cleanup restore those captured poses exactly; a completed
drag is committed through the existing single history transaction. Scrolling
is ignored during a handle drag so its frozen interaction plane stays stable.
No new build, runtime or smoke validation has been run for these additions.

### Multiselect, marquee and group transforms

The Hierarchy uses Qt extended selection (Ctrl toggles; Shift selects a range).
Viewport Ctrl-click toggles an object; Shift-click adds it. Left drag outside a
transform handle draws a marquee: plain drag replaces selection, Shift adds,
and Ctrl toggles intersecting objects. Marquee uses projected visible-corner
bounds, not triangle or depth-buffer visibility; it can include occluded objects
and is conservative around near-plane clipping. Generated terrain members and
inactive objects are excluded from viewport selection. Escape/focus loss cancels
a marquee without changing the previous selection.

Primary selection drives the Inspector and handle pivot (gold bounds); other
selected objects have blue bounds. Viewport handles transform the selected
forest about that pivot. Selected descendants of selected parents are omitted
from the root batch, so parent propagation moves them exactly once. Translation
shares one offset; rotation orbits roots around the primary pivot; scale changes
root spacing in the primary's oriented frame and scales root components. The
engine stores TRS, not shear matrices: nonuniform scaling of differently rotated
roots follows that component-based convention rather than exact shearing. Group
previews are validated before publication; out-of-range candidates leave the
previous valid preview unchanged. Captured poses/Parent caches cover all affected
subtrees for cancellation and one completed drag remains one undo transaction.

Delete selected removes all selected subtrees, without processing nested roots
twice. F focuses their combined bounds. Numeric Inspector fields/component forms
remain primary-only, as stated in the Inspector. Copy, Duplicate and Parenting operate on selected forest roots;
Paste restores the current selected-forest clipboard. Scene Undo stores the
primary object, not a separate history of UI selection changes.

The new selection helpers are local to the Qt editor and do not reuse the
shipping editor's global selection variables. Pending component drafts are
resolved before changing primary selection; Cancel restores the previous
selection. No builds, runtime runs or smoke checks were performed for this batch.

### Forest-wide copy, duplicate and parenting

The Qt editor now uses `editor/object_forest.hpp`, a non-UI helper built on the
shared component-copy routine. It normalizes nested selections to roots, collects
authored descendants once, checks the scene object limit, allocates all copies,
then applies a single mapping across the complete forest. Script entity fields,
Camera/TPS targets and BoneAttachment sources can therefore refer to copies in
other selected subtrees. Selected descendants and the primary object are mapped
back into the new selection. Generated terrain-tree subtrees are excluded.

- **Copy/Paste:** clipboard creation is staged before replacing the old snapshot.
  References outside the copied forest are cleared; roots are detached, with world
  poses preserved. Pasted roots receive collision-free names. The clipboard is
  application-owned/current-project-only, not the system clipboard.
- **Duplicate:** copies the complete selection in place, retaining each root's
  external parent and same-world external references. Descendant names remain
  unchanged; roots receive copy names. Copies are unlinked from prefab-instance
  membership. Duplicate no longer applies the prototype's one-unit X offset.
- **Parent/Detach:** only forest roots are reparented, so nested selected children
  stay attached. A candidate must be cycle-safe for every root. All root changes
  preserve world poses and publish as one scene-history edit.

Forest creation and group parenting snapshot the destination World and restore
it if allocation/remapping/parenting fails before completion. Asset references
retain the engine's shared-asset semantics; source files and terrain assets are
not duplicated. Clipboard copying itself does not dirty the scene. No builds or
smoke tests were run for this implementation batch. The planned arcball and tool-space controls are implemented in the following
section; full interactive/driver validation remains outstanding.

### Arcball, tool-space switching and the single authorized validation pass

Rotate's inner shaded disk starts a free arcball gesture when no constrained
ring is hit. Cursor positions map to a virtual unit sphere in a camera frame
frozen at press time; the shortest quaternion maps the original sphere point to
the current point. The rim clamps smoothly onto the equator; a deterministic
perpendicular axis handles opposite vectors. Ctrl snaps the resulting angle to
15 degrees. Constrained rings remain available for multiple accumulated turns.
Arcball previews use the same selected-forest pivot, undo and cancellation path.

The scene toolbar has a **World / Local** selector; **X** toggles it while the
viewport is focused. Switching cancels an active drag before changing the basis.
Move axes/planes, rotation rings and scale axes all use the selected basis. Local
means the primary object's orientation; world means fixed scene axes. View-plane
movement, the outer view ring and free arcball remain camera-relative in either
mode. Scale changes positions in the chosen frame and signed component lengths
of each root's transformed local basis; the engine cannot represent shear, so
nonaligned/nonuniform scaling retains orientation rather than claiming exact
affine deformation. Uniform scale retains ratios and signs.

One explicit CPU validation was compiled and executed successfully:

```
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror -Isrc     tests/qt_viewport_math.cpp -o <temporary-output>
PASS: 1369 viewport math checks (CPU only; no Qt/GL/smoke launch)
```

It covers sphere mapping, exterior/nonfinite input, opposite vectors, rotation
mapping, 15-degree snapping, orthonormal local axes, world/local scale basis
consistency, zero scales and signed/uniform scaling. The test is opt-in, not
added to automatic CI. Formatting and static diff checks also passed. A Qt SDK
is not installed in this workspace, so this pass did **not** compile the full Qt
editor, launch a GUI, run a smoke test or validate real input/context/driver
behavior. No commit/push or CI dispatch was performed for this pass.

### Part 5, first batch: component-aware Inspector controls

The native component form now renders numeric vectors as compact labeled rows.
Known Collider shape, light mobility and Raycast query type fields use named
selectors matching engine wire values; unknown stored enum values remain intact
until explicitly changed. Nested unknown fields retain the generic fallback.
Color arrays have RGB/RGBA channel labels and a normalized QColorDialog picker;
manual numeric channels remain HDR-capable. Cancel leaves the draft untouched.
Camera viewport arrays remain XYZW, not colors. All controls edit only the draft,
using the existing Apply/validated decode and discard-protection path.

Context guidance now describes collider, lighting, rigid-body, camera, audio and
raycast semantics, including unavailable baking/playback/reference tools. No
assets, colliders or thumbnails are generated by these controls.

This is the **first batch**, not completion of specialized Inspector parity.
Remaining: safe cross-entity selectors (including camera target/TPS/bone/script
references), layer/tag registry selectors, material/submesh workflows, richer
physics/audio/query controls, specialist effect widgets and remaining authoring
sidecar safeguards. Terrain, animation and asset tools retain their dedicated
roadmap parts. Formatting and diff checks only; no build, tests or smoke run.

### Part 5, second batch: registry-backed assignments and query masks

ObjectLayer now offers named stable-index project layers, retaining an existing
unnamed/unknown value until an explicit edit. ObjectTag offers registered project
tags by stored name and retains unregistered assignments without rewriting them.
Neither selector modifies registry sidecars or silently reassigns old objects.
Use **Reload properties** after editing the project registry; it refreshes values
and names only after the existing unapplied-draft confirmation succeeds.

Raycast layerMask has 32 named bit checkboxes plus All/None actions. Unnamed bits
remain visible, bit 31 uses unsigned shifts, and the collision matrix is never
changed. Existing malformed out-of-range masks fall back to the numeric control
and shared Apply validation rather than wrapping on display. Changes remain
component drafts until explicitly applied. These are query authoring controls,
not query execution or viewport previews.

Static inspection, formatting and `git diff --check` only; no compilation, tests,
runtime or smoke checks. Part 5 still needs cross-entity selectors, material and
submesh workflows, richer physics/audio controls, specialist effects widgets and
authoring-sidecar safeguards. Full Qt build/interactive validation also remains.

### Part 5, third batch: explicit scene-reference drafts

Camera now has a scene-target selector. TPSCamera and BoneAttachment are also
available, with target/source selectors and validated settings forms. Choices
show object names plus entity index/generation; None is explicit and generated
terrain-tree objects are excluded. Existing missing handles are shown rather
than rebound to recycled entities. Apply clears handles no longer alive/eligible.
Selectors share component Apply/discard guards and scene-history callbacks.

References stay outside the isolated serialization World: clear before encoding,
force raw wire indices to None before decoding, then restore the selected live
handle after assignment. Raw JSON reference indices are not an assignment API.
This fixes ordinary Camera property edits losing their existing target. Camera
activation is rejected if another scene Camera is already active.

Remaining: bone node selection is numeric; skeleton compatibility, dependency
cycle analysis, attachment preview and script entity fields need dedicated tools.
Material/submesh workflows, richer physics/audio controls, specialist effects
and authoring-sidecar guards remain too. Static inspection, formatting and diff
checks only; no builds, tests, smoke checks or runtime launches.

### Part 5, fourth batch: source skeleton node selection and attachment guards

BoneAttachment now has an explicit **Choose source bone/node** action. It loads
the selected source's skeleton metadata through the existing engine resolver and
presents named, indexed nodes (no model thumbnail, GPU upload or pose preview).
Cancel preserves the draft. The chosen node updates the native Properties form but does not change
the scene until Apply. An enabled attachment whose source
changed requires explicit node selection again to avoid silently reusing a node
index from the old skeleton.

Apply checks enabled, configured attachments before component replacement:
source must be another transformed object, the attached object cannot have a
dynamic RigidBody, source ancestors cannot depend on the attachment or carry an
attachment chain, and cyclic/over-deep hierarchies are rejected. The selected
node must exist in the resolved source skeleton. Empty/disabled components remain
valid incomplete authoring states. Existing source resolution and skeleton-cache
semantics are reused; no runtime attachment evaluation is executed by the picker.
These guards operate when applying BoneAttachment, not as a global invariant on
later hierarchy/physics/model edits; the existing runtime checks remain relevant.

Remaining part 5: script entity-reference editing, material/submesh workflows,
richer physics/audio/query controls, specialized effects controls and authoring
sidecar safeguards. Animation playback/attachment preview remains in part 10.
Formatting/static diff checks only; no builds, tests or smoke checks were run.

### Part 5, fifth batch: existing Luau reference field assignments

Components now offers **Edit Luau entity-reference fields**. The modal editor
lists reference fields from every existing Luau attachment, preserving their
stored field names and declared reference types. Choices are filtered through
the engine's `exportHasComponent` registry, include explicit None, and show
index/generation identities. Generated terrain-tree objects are excluded.
Missing/incompatible existing values are labeled and retained unless changed.

Apply stages changes in a copy of the current LuauScript component, checks that
attachment paths and reference declarations/values have not changed while the
dialog was open, and revalidates every newly selected target. An incompatible
selection blocks the entire Apply rather than committing some fields. Unedited
scalar/string/vector fields and script metadata stay intact. Cancel and a no-op
Apply create no scene edit. Opening the dialog respects any pending component
draft; a successful change uses the existing scene-history/dirty callback.

This edits **already stored reference values only**. It does not execute Luau,
parse source, refresh exports, add/remove scripts or fields, change declared types,
or write source/assets. Those authoring/runtime tools remain in the scripting
phase. Remaining Inspector work: material/submesh workflows, richer physics,
audio and query controls, specialist effects controls, and sidecar safeguards.
Only static inspection, formatting and diff checks were performed; no builds,
tests, runtime launches or smoke checks.

### Part 5, sixth batch: MeshRenderer material-instance authoring

The MeshRenderer form now presents all eight material override bits as named
checkboxes (color, texture, normal map, shader, normal strength, tiling, specular,
opacity). The nested material shader uses the engine's six named shader choices.
Stored values remain separate from override enablement: unchecked channels
inherit, and editing a value does not silently turn its override on.

**Load assigned .mat into instance draft** explicitly reads the material path in
the current Properties draft, validates it through `loadMaterial`, copies values
and enables all eight overrides. **Clear instance overrides** clears the mask
without erasing stored values or the assignment. Both operations update the
native property form and remain unapplied component drafts. Failed asset loads
leave the draft unchanged. Existing Apply validation, undo callback and discard guards still
control publication to the scene.

These actions never save a shared material or generate thumbnails. Shared .mat
editing/creation and imported submesh management are still outstanding; asset
sidecar edits need explicit-save and dirty-state safeguards. Other remaining
Inspector work: richer physics/audio/query controls and specialist effects
controls. Full editor build/interactive validation remains outstanding. Static
inspection, formatting and diff checks only; no builds, tests or smoke checks.

### Part 5, final authoring batch and stopping point

Additional local implementation:

- Shared `.mat` editor/creator with explicit Save, validation, unsaved-discard
  confirmation, existing-file change detection and refusal to overwrite an
  existing file when creating. These sidecar writes are explicitly separate from
  scene undo. Creating a file never silently assigns it to an object.
- Model-part material assignments for renderers on the selected object and its
  descendants. Assignments are project-relative; nonempty materials must load
  successfully. Optional per-part override reset is explicit. Apply stages all
  changes, rechecks entity/model/assignment/hierarchy identities, snapshots the
  World and rolls back if publication fails. Cancel prompts for dirty drafts.
  This edits scene renderer parts, not imported model topology or source files.
- Physics/audio/query draft actions: component defaults, zero authored rigid-body
  velocities, 2D/3D spatial blend and all/no query layers. None starts simulation,
  playback or a physics query. Audio ranges and collider mesh-detail controls
  follow their supported domains.
- Particle shape/blend/sprite names, end-color controls, decal layer masks,
  camera-effect labels/ranges, Recoil field-table ranges and laser/shaft/fog/decal
  numeric domains. Cross-field constraints remain validated by the engine on
  Apply rather than silently rewriting related fields.
- Native Recoil sequence table with add/remove keys and numeric editing; Apply
  enforces ordered times, strength ranges and the existing 256-key format limit.

**Status: substantial Inspector authoring implementation, not a verified/full
parity sign-off.** Remaining part-5 gaps are interactive physics/query previews,
audio audition and a complete audit against the old specialized Inspectors;
imported model topology/submesh restructuring is not implemented by the scene-part
assignment editor. Full Qt compilation and real widget/input/undo/sidecar
validation are outstanding. This batch deliberately does not start part 6.

Formatting and `git diff --check` passed. No builds, tests, smoke checks, runtime
launches, commits or pushes were performed. The previous single authorized math
validation does not cover these Inspector changes.

### Part 5 implementation closure (supersedes earlier batch gap lists)

The remaining Inspector preview paths are now implemented:

- **Audio audition:** an explicit modal Play/Stop action uses the existing
  AudioPreview/miniaudio backend and current validated AudioSource draft clip.
  A dialog-owned timer pumps audio; closing stops playback and releases its
  device. This auditions the raw clip, not a simulated scene mix; scene
  spatialization, scripting and lifecycle belong to the Play phase.
- **Physics/query preview:** explicit action snapshots the World, validates and
  overlays the current Collider/RigidBody/Raycast draft in that snapshot, creates
  an isolated native Physics backend and synchronizes it with dt=0. No fixed
  solver step or scene mutation occurs. Native line/fan/sphere queries use the
  existing queryScene implementation, layer/trigger filters and collider source
  resolution. A pannable top-down XZ view displays primitive collider wires,
  query extent and hits; a table lists hit identity/distance/position. Fit View
  and reopening provide navigation/refresh. Mesh colliders participate in native
  queries but their wire geometry is not drawn by this diagnostic view.
- **Environment Inspector audit:** added River and Water validated component
  adapters, named water shaders (without the removed screen-space style), and
  native local-XYZ curve-point tables with append/remove within format limits.

The static audit compared the original Inspector component list/reference and
material paths against the native panel. Scene component field authoring is
available through native forms only; unknown/oversized values are preserved but
not directly editable. Shared materials, existing script references, bone source/nodes,
physics/query diagnostics, audio audition and instance-part material assignment
are covered. Transform/hierarchy selection remains in the main Inspector.

**Scope correction:** earlier reports called imported submesh *restructuring* an
Inspector blocker. The existing engine imports model parts and instantiates them
as renderer objects; it does not provide a topology-editing Inspector. Part 5's
scene-part assignment dialog handles their material instances. Source import,
conversion/settings and model placement/viewers remain part 6, not a newly
promised mesh topology editor. Terrain tools remain part 7; script declaration/
source tools part 9; animation graphs/playback and attachment animation previews
part 10; baking part 11. Their adapters do not imply those later tools are done.

**Part 5 authoring/diagnostic implementation is closed; validation is not.**
No Qt build or live UI/native-physics/audio execution was performed. Formatting
and static diff checks passed only. Full Qt compilation and interactive checking
of draft guards, undo, sidecar saves, native query results and device teardown
remain required before a parity/release sign-off. The previous authorized CPU
math test does not validate Inspector work. No smoke tests, commits or pushes.
Stop here: do not begin part 6 as part of this task.

### Part 6, first batch: explicit asset viewers and action separation

Double-clicking model/prefab assets now opens a separate Qt-owned OpenGL view
backed by the production QtSceneView renderer and an isolated World. It never
places objects into the open scene or executes their gameplay scripts/physics.
Frame Asset, orbit/pan/zoom and demand-driven streaming are available. Model
parts use their authored material assignments. Prefab rendering uses the viewer's
own primitive handles; viewer cleanup occurs before its World is destroyed.
There are no generated prefab/model thumbnails or background preview renders.

Double-clicking a material opens the explicit-save shared material editor;
supported Qt raster formats open a pannable Fit/1:1 texture viewer; WAV/MP3 open
the explicit Play/Stop audition dialog. Unsupported formats report that no
viewer is available rather than being placed in the scene or opened externally.
Context actions explicitly **Place in scene** for models/prefabs and **Assign to
selected mesh** for materials retain the existing scene-edit/history paths.
The filesystem tree itself remains read-only; only explicitly saved materials
write assets in this batch.

Part 6 is not complete: native engine texture formats/TGA/HDR viewing, model
animation/clip controls, import/conversion/settings, asset create/rename/move/
trash/restore/dependency handling and remaining specialized viewers are pending.
Asset viewer framing can require Frame Asset after asynchronous geometry loads.
Part 5 and earlier Qt changes also still require full build/runtime validation.
Static inspection, formatting and diff checks only; no builds, tests, smoke
checks, commits or pushes were performed.

### Part 6, second batch: engine texture formats and HDR inspection

The explicit texture viewer now uses a separate CPU document decoder backed by
the engine's existing stb image implementation and `readAssetBytes` container
reader. PNG/JPEG/BMP/TGA and Radiance HDR, including lossless `.letex`/`.lehdr`
containers, follow the engine decode path rather than relying on optional Qt
image plugins. GIF/WebP retain the Qt-plugin path and report decode errors when
unsupported. No thumbnail cache is read/written and no GPU texture upload occurs
outside the explicit viewer's ordinary Qt display pixmap.

LDR pixels retain alpha. HDR documents retain original linear float samples;
exposure (EV) and gamma controls regenerate only the displayed 8-bit image using
Reinhard tone mapping. Negative/nonfinite radiance is sanitized for display.
Fit, 1:1 and panning remain available; closing releases the CPU document. Source
files and project/scene dirty state are untouched. Decoder length, image-layout
integer overflow and native allocation failures are checked, without adding a
viewer memory budget or arbitrary image-size cap.

Pending part 6: model animation/clip controls, import/conversion/settings, asset
creation/rename/move/trash/restore, dependency handling and remaining specialized
viewers. All recent Qt changes still need full compilation and interactive
validation. Only static inspection, formatting and diff checks were performed;
no builds, tests, smoke checks, commits or pushes.

### Part 6, third batch: isolated model animation transport

Model viewers now read and validate the model's existing animation metadata and
show transport controls **only when clips exist**. Clip selection, numeric time
scrubbing, Play/Pause/Stop, loop, playback speed and Bind Pose reset affect only
the viewer's isolated World. A dedicated model root carries Animation state;
rendered parts inherit it through Parent, using the production renderer's
existing animated-model path. Timing uses elapsed monotonic time with a separate
unrounded playhead; display rounding does not change playback rate. End-of-clip
behavior respects loop; Stop goes to time zero and Bind Pose disables pose
sampling. Invalid clips report an error and hide the transport panel.

This does not execute scene scripts, physics, animation events or state machines,
write clips, or create an animation panel for static models. Prefab animation
transport, clip cross-fades/export and advanced animation authoring remain
pending (advanced authoring is part 10). Other part-6 work remains import/
conversion/settings, asset creation/rename/move/trash/restore, dependencies and
remaining specialized viewers. Only static inspection, formatting and diff
checks were performed; no builds, tests, smoke checks, commits or pushes.

### Part 6, fourth batch: native source-preserving imports

The Assets menu now imports multiple files or an entire folder. A destination
folder can be chosen by selecting/right-clicking it in the browser; the worker
captures the asset root and destination before starting. Folder imports preserve
dependency layout. Single OBJ/FBX/M3D/VOX imports use the existing source-copy and
companion preflight/rollback helper with worker-side revision publication disabled.
No model decoding/conversion or GPU upload is triggered by this import path.
Supported raster/HDR imports use the existing lossless `.letex`/`.lehdr` helper;
other files use the existing safe asset-copy helper. glTF/GLB/Blender model-file
imports are rejected. Source files are never changed or existing destinations
silently replaced; backend path, symlink and file-format checks remain in force.

A modal result window owns the async worker and prevents closing/project switching
while files are being published; the UI event loop remains responsive. After the
batch, each input reports its destination or error. Earlier successes are retained
when another input fails; this is explicitly not an all-or-nothing batch or scene
undo operation. Renderer cache revision invalidation happens on the UI thread,
including possible partial-failure paths. No detached background filesystem work
survives the dialog. Import cancellation/progress-by-item remain future work.

Part 6 still needs explicit conversion/settings, create/rename/move/trash/restore
with dependency handling, prefab/clip blending/export and remaining asset viewers.
Only static inspection, formatting and diff checks were performed; no builds,
tests, smoke checks, commits or pushes.

### Part 6, fifth batch: explicit offline model conversion

Source-model context menus now offer **Convert to new .lemesh** for OBJ/FBX/M3D/
VOX. The destination must be inside the current asset root, have `.lemesh`
extension and not already exist. No source mutation, implicit placement or scene
undo entry occurs. Ordinary import/viewing remains source-preserving and does
not cook geometry.

The action owns a QProcess invoking the current Qt executable with an argument
vector. A new `--convert-model SOURCE OUTPUT` entry path runs the existing engine
converter **before QApplication construction**, so the converter subprocess does
not open a display, OpenGL context or launcher. Diagnostics are continuously
drained, terminal controls stripped and a bounded tail displayed. Closing is
blocked until exit; failed startup/crash/nonzero exit are reported and successful
output publication invalidates renderer model caches on the UI thread. The
existing converter retains its validation, no-overwrite and staging cleanup
semantics. No separate legacy-editor executable is required in the Qt package.

Still pending part 6: import settings, create/rename/move/trash/restore and
dependency handling, remaining animation/viewer features, import progress and
cancellation. Only static inspection, formatting and diff checks were performed;
no converter was launched, and no builds, tests, smoke checks, commits or pushes
were performed.

### Part 6, sixth batch: explicit shared model import settings

Model assets now expose **Model import settings** in the context menu. The native
dialog follows validated shared-settings ownership, rejects cycles/deep chains,
shows the exact saved file, current scale, part count and model warnings. Scale
uses the engine's supported range and existing geometry-bound validation.

Source/streamed models save their small `.import.json` sidecar; legacy model
documents use the existing document-save path. The distinction and shared-instance
impact are shown before Save. Unsaved edits require discard confirmation, and
source/settings existence, size and timestamps are compared before saving to
avoid overwriting detected external changes. No model conversion, scene undo
entry, collider creation or automatic collider resizing occurs. The existing
shared revision mechanism invalidates renderer caches after successful Save.

Remaining part 6: asset create/rename/move/trash/restore with dependency handling,
remaining animation/viewer features, import progress/cancellation and full Qt
validation. Only static inspection, formatting and diff checks were performed;
no builds, tests, smoke checks, commits or pushes.

### Part 6, seventh batch: recoverable file Trash and session restore

Asset file context menus now offer **Move file to Trash**, with an explicit
warning that references are not rewritten and scene undo does not restore files.
The engine's platform TrashFile receipt implementation is reused. An existing
`.import.json` sidecar travels with the owner; independent sidecar deletion,
scene/project document deletion, symlinks and directory deletion are blocked in
this batch. No permanent-delete fallback is introduced.

**Assets > Restore last trashed asset** restores the latest retained batch for
the active canonical asset root. Receipts remain available across project/root
switches in the same editor session. Restore re-resolves destination paths,
preflights conflicts and missing desktop Trash entries, and never replaces an
existing destination. Trash failure attempts rollback; incomplete native-move or
restore recovery retains receipts instead of forgetting recoverable files.
Partial restores retain unfinished members. Desktop Trash may be emptied
externally; session receipts are not a persistent cross-restart restore catalog.

Scene/asset references are deliberately left untouched, including on restore;
cache invalidation requests redraw without pruning or silently saving the scene.
This is recoverability, not dependency-aware deletion. Pending part 6: asset
creation/rename/move and dependency analysis/remapping, folder deletion handling,
remaining animation/viewers and import progress/cancellation. Formatting and
static diff checks only; no builds, tests, smoke checks or actual Trash operations
were performed while implementing this batch. Changes remain local/uncommitted.

### Part 6, eighth batch: explicit native asset creation

Assets > Create and folder/background context menus can create folders, Luau
scripts, plain text, shared materials and a prefab copy of the primary selected
subtree. Destinations stay inside the captured asset root; portable leaf-name,
reserved-device-name, extension, existing-file and symlink checks apply. Script,
text and prefab writes use QFile NewOnly so a file appearing after the chooser
is not overwritten. New shared materials retain their explicit Save/Cancel flow.

Prefab creation uses the forest copier in a private World, preserving subtree
names and remapping internal references while clearing external links. It never
links/replaces the selected object. Terrain-containing subtrees are rejected
rather than silently saving authoring sidecars before the terrain migration.
New scripts are not executed, attached or used to refresh declarations. Creation
is filesystem-only, separate from scene undo, and invalidates asset caches.

Remaining part 6: rename/move and dependency analysis/remapping, folder deletion
handling, remaining animation/viewers and import progress/cancellation. Full Qt
build and interactive validation remain outstanding. Static inspection,
formatting and diff checks only; no builds, tests, smoke checks, commits or pushes.

### Part 6, ninth batch: read-only reference candidate inspection

Asset file context menus now offer **Find reference candidates**. The dialog
captures the current committed scene (excluding unapplied Inspector drafts) on
the UI thread, then scans asset files on an owned worker. Full-path and
basename-only matches are reported separately; the latter intentionally includes
possible relative references/false positives. File content is searched in
streaming chunks with overlap so a match crossing a chunk boundary is retained.
Symlinks are not traversed and inaccessible/read-error entries are reported;
a traversal failure reports an incomplete scan rather than claiming success.

This is explicitly **not a complete dependency graph or safe-delete proof**.
Compressed/encoded members, constructed script paths, transformed relative paths
and documents outside Assets can be missed; binary matches can be unrelated and
files may change during inspection. The UI makes these limits visible. No
reference/file rewrite, rename, move, delete or scene dirty-state change occurs.
The worker is owned until completion, not detached across project switching.

Pending part 6: transactional rename/move and authoritative dependency remapping,
folder deletion handling, remaining animation/viewer features and import progress/
cancellation. Only static inspection, formatting and diff checks were performed;
no builds, tests, smoke checks, commits or pushes.

### Part 6, tenth batch: guarded file rename/move without remapping

Standalone asset files now offer explicitly labeled **Rename file (no remapping)**
and **Move file (no remapping)** context actions. Both run the candidate scan and
block if it reports scene matches, file matches, symlink/unreadable warnings or
an incomplete scan. An additional confirmation makes clear that dynamic/encoded
references can be missed and no reference rewrite or scene-undo entry occurs.
This is deliberately not a dependency-preserving relocation feature.

The destination must be inside Assets with an existing parent, a portable leaf
name, the same extension and no existing file/sidecar. QFile rename refuses to
replace a file that appears after preflight. A model import sidecar travels with
the owner; sidecar failure attempts main-file rollback and reports explicit
recovery paths if rollback itself fails. Source timestamp/size and the captured
open-scene document are rechecked before publication. The filesystem scan is not
an atomic snapshot and external mutations remain a limitation.

Folders, scene/project files, embedded members, independent import sidecars and
file symlinks are blocked. Source-model and script moves between folders are
also blocked pending relative dependency relocation. Same-folder source/script
renames still require the explicit no-remapping warning. Asset cache revisions
are invalidated after success; references are not silently pruned.

Remaining part 6: dependency-preserving transactional remapping, folder move/
delete handling, remaining animation/viewers and import progress/cancellation.
Only static inspection, formatting and diff checks were performed; no actual
rename/move, builds, tests, smoke checks, commits or pushes.

### Part 6, eleventh batch: live import progress and cooperative cancellation

The import dialog now shows completed-item count, total queue length and the
active source path, and streams each item's success/error report while the worker
runs. Shared progress is protected by a mutex; cancellation uses an atomic flag.
Only the UI thread accesses widgets or publishes renderer cache revisions.

**Cancel queued imports**, Escape or window-close requests cancellation without
detaching/killing an active file mutation. The current file/folder completes its
backend operation; the worker checks cancellation before starting another item.
The dialog remains open until the worker exits, then reports completed/not-started
counts. Completed imports are retained, not rolled back. No byte-level progress
or mid-file/mid-folder cancellation is claimed. Worker failure is reported distinctly
from normal completion/cancellation. Source paths are rendered as plain text.

Remaining part 6: dependency-preserving remapping, folder move/deletion handling,
remaining animation/viewer features and full Qt build/runtime validation. Static
inspection, formatting and diff checks only; no builds, tests, smoke checks,
commits or pushes.

### Part 6, twelfth batch: model-viewer clip cross-fades

Model animation transport now has opt-in **Blend clip changes** and a cross-fade
seconds control. Selecting a clip during playback fades from the outgoing clip
while advancing its source time; selecting another during that fade captures the
currently blended local TRS pose and uses it as a frozen source, avoiding an
interruption snap. Pose counts are checked before publishing an interrupted
blend. All state remains on the isolated viewer Animation owner and uses the
production renderer's existing blend fields.

Pause freezes the blend. Scrubbing, Stop and Bind Pose clear it. Fade progression
uses the viewer playback speed and valid clip durations; looping/clamping applies
to outgoing source time. A failed clip change reports an error and restores the
selector instead of publishing a partial blend. Animation controls remain hidden
for models with no clips. No scene scripts/events or asset writes are triggered.

Remaining part 6: dependency-preserving remapping, folder move/deletion handling,
prefab animation targeting, clip export and remaining specialized viewers; full
Qt compilation and interactive validation remain outstanding. Static inspection,
formatting and diff checks only; no builds, tests, smoke checks, commits or pushes.

### Part 6, thirteenth batch: selected model clip reference export

Models with valid clips now show **Export selected clip reference (.leanim)**.
The action pauses transport and writes a new validated LegacyEngineAnimation
asset referencing the model path and selected modelAnimation index, with the
source clip duration and no duplicated property tracks. This is a reusable model
clip reference, not a self-contained baked skeleton/key export, trim operation,
or export of the current blended pose. It does not attach an Animation component
or change any scene assignment.

The destination must be a new project-local `.leanim` with a portable filename;
NewOnly file creation refuses overwrite even after the picker. Model source
size/timestamp are checked both before and after choosing a destination; detected
changes require reopening the viewer. Export is explicit asset IO, separate from
scene undo. Controls remain absent for models without clips.

Remaining part 6: dependency-preserving remapping, folder move/deletion handling,
prefab animation targeting, standalone animation/cubemap and remaining viewers;
full Qt build/runtime validation is still outstanding. Static inspection,
formatting and diff checks only; no builds, tests, smoke checks, commits or pushes.

### Part 6, fourteenth batch: explicit cubemap editor and draft preview

Double-click/context-open of `.cubemap` now opens a native six-face property
editor. Each face supports a project-relative asset picker; engine face ordering
is documented as right/left/top/bottom/front/back = +X/−X/+Y/−Y/−Z/+Z. Format,
version and face path types are validated. Save is explicit, affects the shared
asset and is separate from scene undo. Cancel/close asks before discarding edits;
a changed on-disk JSON baseline blocks Save instead of overwriting detected
external changes. Successful Save invalidates asset caches.

**Preview current draft** opens a separate Qt-owned production-renderer view
containing only the draft Skybox in a private World. Orbit navigation is enabled;
no scene skybox assignment, script/physics execution, thumbnail generation or
implicit save occurs. Preview renderer/context cleanup precedes World destruction.
Face-image decode/dimension compatibility remains the renderer's responsibility;
path validation is not proof that every referenced face image is usable.

Remaining part 6: dependency-preserving remapping, folder move/deletion handling,
prefab animation targeting, standalone animation and remaining specialized
viewers; full Qt build and interactive validation are still outstanding. Static
inspection, formatting and diff checks only; no builds, tests, smoke checks,
commits or pushes.

### Part 6, fifteenth batch: standalone animation inspection and target preview

Opening `.leanim` now loads it through the engine clip validator and shows source
model/index, duration, hierarchy targets, properties and key counts in a read-only
native dialog. Track/key authoring is still part 10. Model-reference clips can
preview their model directly; property clips require an explicit project prefab
target. Any unresolved target/property blocks initialization rather than silently
playing an incomplete hierarchy. Model clips targeting prefabs require a matching
renderer model/settings owner.

Preview runs in a private World and Qt-owned production-renderer widget. It has
Play/Pause/Stop, scrubbing, looping, baseline reset and Frame Target. Each sample
restores authored transform/parent state and affected property baselines before
using `applyAnimationClip`, so scrubbing does not accumulate transform changes.
Per-frame sampling does not clone the entire prefab or discard streamed renderer
leases. Explicit baseline reset may restore the private snapshot. No scripts,
physics, audio, animation events, asset writes or scene assignments run.

Static review also corrected prefab-viewer AssetManager ownership to provide the
mutable private manager expected by the shared prefab spawning API. Remaining
part 6: dependency-preserving remapping, folder move/deletion handling, broader
prefab animation-owner/clip discovery and remaining specialized viewers. Full Qt
build/runtime validation is outstanding. Formatting/static diff checks only; no
builds, tests, smoke checks, commits or pushes.

### Part 6, sixteenth batch: assigned prefab animation discovery

Prefab viewers now inspect the spawned prefab for direct `Animation` components
and `Animator` controller state clips. Every valid owner/clip pair is listed with
its object hierarchy path and clip filename, so prefabs containing several
animation owners can be inspected without opening the scene. Model-reference
clips require a renderer on or beneath that owner whose model or settings owner matches
the clip. Property tracks are resolved against the owner hierarchy, and affected
non-transform properties are captured for restoration. Invalid or missing clips
are reported individually instead of preventing the rest of the prefab from
opening.

Playback uses the existing transport controls (Play/Pause/Stop, scrub, loop and
speed) in the isolated production-renderer view. Each sample restores authored
transform/parent and affected property baselines before applying the selected
clip, preventing scrub accumulation. Bind pose restores the complete private
prefab baseline. Animator entries preview one state clip at a time; controller
parameters, transitions, events and runtime Animator execution are not simulated.
No scene assignment, asset write, script, physics or audio execution occurs.

Static inspection, formatting and diff checks only. No builds, tests or smoke
checks ran. Remaining part 6: dependency-preserving remapping, folder move/deletion
handling and remaining specialized viewers; full Qt build/runtime validation is
still outstanding.

### Part 6, seventeenth batch: dependency-preserving rename/move

Rename and Move now offer **Move and rewrite references** in addition to moving
without rewriting. The action first runs the existing read-only reference scan,
then asks how to continue. Rewriting updates literal references in the open scene
(components for meshes, models, materials, terrain layers, colliders, lights,
particle textures, animation clips/models, Animator controllers, prefab
instances, audio clips, skyboxes and script attachment paths) and in compatible
asset documents: `.leanim`, `.prefab`, `.level`, `.cubemap`, `.terrain`,
`.controller`, material assets, and standalone model documents (subasset names,
data/settings paths, part meshes/materials and embedded member settings). Model
and material runtime leases are released so the renderer rebinds to the new paths.

The scene rewrite is committed to scene Undo. Asset documents are written
directly and are not covered by scene Undo. The open scene file on disk is not
rewritten behind the editor's back; its in-memory document is marked dirty and is
updated by the normal Save path. Individual documents that cannot be read or
written are reported and do not abort the rest. Basename-only candidates,
dynamic/constructed script paths and compressed/encoded members that do not
contain the literal old path remain outside this remapper and are called out in
the confirmation dialog. Cross-folder moves of source models and scripts, scene/
project files, embedded members and folders stay blocked. Moving without
rewriting remains available explicitly.

Static inspection, formatting and diff checks only. No builds, tests or smoke
checks ran. Remaining part 6: folder move/deletion handling and remaining
specialized viewers; full Qt build/runtime validation is still outstanding.

### Part 6, eighteenth batch: folder rename/move and folder Trash

Asset folders now have context actions for rename, move, reference inspection and
Move to Trash. Folder rename/move reuses the reference scan and the same
rewrite/keep choice as files: folder-prefix references (including members and
`dataFolder` values) and the open scene are rewritten when requested. A folder
cannot be moved into itself, onto an existing path, or across filesystems; the
tree is renamed as a unit and cross-filesystem moves are reported rather than
copied. Folders containing the open scene cannot be moved or trashed, and the
Assets root itself is protected.

Folder Trash moves the whole tree as one session receipt. Folders containing
symlinks, special files or scene/project documents are rejected so ambiguous or
destructive cases stay explicit; ordinary model folders with import sidecars are
allowed. Restore uses the existing session receipt path and does not rewrite
scene references. The reference scan now accepts folders: it searches for the
folder path followed by `/` (member references) or a closing quote (an exact
folder value), and deliberately does not report bare folder-name matches.

Static inspection, formatting and diff checks only. No builds, tests or smoke
checks ran. Remaining part 6: remaining specialized viewers and broader folder
deletion policies; full Qt build/runtime validation is still outstanding.

### Part 6, nineteenth batch: text, controller and terrain viewers

Double-click/context-open now provides explicit read-only viewers for three more
asset types. Scripts and plain-text formats (`.luau`, `.lua`, `.ls`, `.txt`,
`.json`, `.md`, `.xml`, `.csv`, shader/config extensions) open in a monospace
text viewer with byte/line counts; files above 8 MiB are rejected and invalid
UTF-8 bytes are replaced. `.controller` files are parsed by the engine Animator
decoder and summarized: entry state, typed parameters, states with looping and
clip paths, every state clip load-checked through the animation decoder, and
transitions with fade, exit time and conditions. `.terrain` files are parsed by
the engine terrain decoder and summarized: resolution, size, texture reference
span, edge displacement, lightmap, four layers with normal maps/materials/tiling,
and foliage prototype/instance counts (32 MiB limit).

All three views are read-only; none executes Animator logic, generates thumbnails
or modifies assets. Script editing remains part of the scripting tools migration,
controller authoring part of the animation editor migration, and terrain
authoring part of the Terrain Inspector migration.

Static inspection, formatting and diff checks only. No builds, tests or smoke
checks ran. Remaining part 6: any further specialized viewers and broader folder
deletion policies; full Qt build/runtime validation is still outstanding.

### Part 6, completion: remote build validation

Part 6 implementation is complete locally. The branch was pushed and the remote
Linux Qt build compiled the Qt editor and companion tools successfully with
prebuilt engine dependencies, then produced the packaged Qt test artifact
(workflow run 48295461759). The Linux engine/ImGui build and Windows 7 MSVCRT
build also passed, confirming the shared editor/project header changes remain
portable. No smoke test was requested or run, so interactive viewer, import,
rename/move and Trash behavior remains unverified at runtime; the packaged
artifact was uploaded but not executed. Next: part 7 Terrain Inspector.

### Part 7, first batch: native Terrain Inspector

A new **Terrain** dock (tabbed with the Inspector) provides the native
terrain authoring surface. It activates when the selected object has a Terrain
component and loads the terrain asset through the engine loader when needed.
The **Terrain** tab exposes Raise/Lower/Smooth/Flatten/Paint tools, the 15
engine brush shapes, radius, strength, falloff, flatten height and paint layer.
The **Grass** and **Trees** tabs edit up to 16 prototypes each (asset picker,
tint, billboard, width/height, random scale, draw distance) and the placement
rate.

With **Enable Scene brush** checked, left-dragging the viewport raycasts the
selected heightfield and applies the active tool; the brush ring is projected
onto the actual terrain surface and follows the pointer. Shift-drag erases
foliage. Alt+left orbit, right-drag free-look, middle-drag pan and wheel zoom
remain camera controls. Strokes commit to scene Undo at press and release; the terrain's
sculpting flag suppresses per-frame collision rebuilds during a stroke.
Per-frame edits mark the scene dirty without creating Undo entries.

The Terrain tab also provides footprint resize (heights and texture density
preserved), individual perimeter-edge movement from existing geometry, baked
atlas clearing, explicit `.terrain` save, heightmap import with scale/offset,
and replacement with a flat terrain. Tree prototypes keep authored prefab
colliders; no collider is created automatically.

Static inspection, formatting and diff checks only. No builds, tests or smoke
checks ran. Next: terrain edge handles in the viewport, terrain layer material
editing, and full validation of this batch.

### Part 7, second batch: terrain layer materials and viewport edge handles

The Terrain tab now includes a **Material layers** group. Four layers can be
selected and edited independently: a material asset (`.mat`), a direct albedo
texture, a direct normal map, normal strength, tint and tiles per reference
span. A material asset supplies albedo and normal maps; the direct map fields
apply when no material is selected, and tint, strength and tiling multiply the
material settings. Asset choices are restricted to files inside the project's
Assets folder, validated with the engine's material/texture path rules, and
committed to scene Undo together with the layer edit. Editing a layer drops the
renderer's cached texture and material leases so the next frame reloads them.

The viewport draws the selected terrain's four perimeter rows as cyan lines
with a circular handle at each edge midpoint. Dragging a handle moves only that
perimeter row from its existing geometry; interior samples and the other edges
stay fixed, and inward travel stops at the adjacent row to avoid folded cells.
Each gesture re-evaluates from a snapshot taken at press, so shrinking and then
expanding an edge in one drag does not permanently delete foliage. Press and
release each commit one Undo entry, and the panel's edge spin boxes refresh
after the gesture. Edge handles take priority over the terrain brush when the
pointer is within nine pixels of a handle; Alt+left remains camera orbit.

### Part 8, first batch: native Play mode

A new **Game** menu provides Play (F5), Pause/Resume (F6) and Stop (F7), and the
Qt editor now runs the engine's gameplay runtime natively. Play snapshots the
scene into the editor's history-safe `PlayMode` store and starts the same
systems the legacy editor uses: Luau scripting (with the full script services —
scene/component queries, prefab spawning, level requests), Jolt physics with
fixed-step callbacks, the animation system, audio, particles, lasers, vehicle
wheel meshes, bone attachments and the FPS/TPS camera rigs including recoil.
Character controllers run inside the physics fixed step, exactly as in the
legacy editor. A latched physics fault pauses Play and reports the fault in the
Console instead of freezing silently. Stop stops the systems and adopts the
snapshot back, restoring the scene, selection and camera.

Rendering switches to the **active game camera** for the duration of Play: the
viewport builds the view-projection from the active `Camera` component (with
recoil applied), passes its camera effects to the production renderer and hides
the authoring grid, gizmos, selection boxes and terrain handles for that frame.
Without an active camera the editor camera keeps rendering.

Gameplay input is wired from Qt events into the engine's `InputState`: key
presses map to SDL scancodes (letters, digits, F-keys, navigation and editing
keys) so existing bindings keep working, mouse buttons map to the engine's
1..3 slots, and the wheel feeds `wheelX/wheelY`. Clicking the viewport captures
the cursor (blank cursor, mouse grab) and relative motion feeds `dx/dy`; the
cursor is warped back when it approaches the window edge. Escape releases the
cursor without leaving Play, and F5/F6/F7 still reach the menu shortcuts.
Script `mouseLock` requests are honoured through the same capture path.

Scope notes: in-Play level transitions, script mouse hover picking, the
navigation system and the separate Game window arrived in later batches
(described below). Static inspection, formatting and diff checks only — no
builds, tests or smoke checks ran for this batch.

### Part 9: native Luau script editor

Double-clicking a `.luau`, `.lua` or `.ls` asset now opens a **Luau script**
editor instead of the read-only text viewer. The dialog loads the file, shows
compiler diagnostics (row, column, message) from the engine's own Luau checker,
and jumps to a diagnostic's line on double-click. **Check (F7)** re-runs the
checker, **Save (Ctrl+S)** writes atomically through `QSaveFile`, and **Reload**
discards local edits. Saved changes take effect the next time Play starts.
The editor completes what you type: the engine API (globals, callbacks and
types from `data/luau-api.json`), members after `.` or `:` from the Luau type
definitions, the exported types and functions of the project's own scripts and
the variables in the current file. Choose with **↑/↓** and accept with
**Enter** or **Tab**; **Esc** closes the list.
Scripts remain plain project assets, so the Assets dock, rename/move, reference
scanning and Trash all keep working on them.

### Part 10, first batch: native Animator controller editor

`.controller` assets now open in an **Animator controller** dialog, and
**Assets → New animator controller…** creates one. The dialog edits the entry
state, the parameter table (name, Bool/Int/Float type, default), the state table
(id, display name, clip, loop) and the transition table (from/to combos, fade,
exit time, has-exit-time and conditions). Conditions are written as
`parameter comparison value; …`. Clip selection is restricted to animation
assets inside the project. **Save** validates the document with the engine's own
`parseController` before writing it back, and **Save && assign to selection**
also points the selected object's Animator at the controller. Removing a state
removes its transitions and repairs the entry state.

At this point in the migration the animation timeline/curve editor was still
ImGui-only. The native clip-editor follow-up below supersedes that historical
status and describes the editor's current authoring workflows.

### Part 11, first batch: native game export

**File → Export game…** opens the native export dialog. It edits game name,
company, version, description, copyright, icon, output folder, player template,
start level, archive chunk size and debug mode, and persists them to the same
`Settings/Export.json` the legacy editor uses. **Export** validates the settings
with the engine, encodes the open scene (or loads and encodes the requested
start level), then runs `GameExport::build` on a worker thread with an
indeterminate progress bar; the result or the validation error — including the
case-conflict file list — is reported in the dialog. Output is never
overwritten: the engine builds into a private sibling directory.

At this point in the migration these surfaces were still ImGui-only. The
following native-baking and later parity sections record their Qt ports; this
milestone note is historical, not a list of current gaps.

### Part 11, second batch: native lightmapping and occlusion baking

**View → Lighting (bake)…** opens the native lightmapping dialog. It gathers the
same eligible receivers as the legacy Lighting window (static meshes and
terrains, excluding animated, character-driven, camera and dynamic-rigid-body
objects and their animated parents) and the same static light sources
(Directional/Point/Spot with Mode Static, enabled, positive intensity). Quality
selects 8/16/32 texels per metre and the matching 256/512/1024 atlas, and the
dialog exposes shadow ray bias and soft shadow samples. The bake runs on the
shared worker pool with a progress bar and a Cancel button. The result is
published only if the project root, asset revision, scene signature and static
state are all unchanged; otherwise the bake is discarded with an explanation
instead of being applied to a scene that moved. Publishing writes the atlas
assignments to meshes/terrains and the manifest path to the participating
lights, wrapped in two Undo commits.

**View → Occlusion culling…** opens the native occlusion dialog. It loads the
level's bake from `Settings/Occlusion_<hash>.json` into the production
renderer's occlusion state, lets you enable or disable culling, bakes static
opaque triangles (models plus the built-in plane/box/sphere/capsule/cone
geometry; editor lines and unknown geometry never occlude), saves the document
back, and clears the bake and its file. Bakes are shared with the legacy editor
through the same file format and hash.

At this point in the migration navmesh baking, the Profiler and River editor
were still ImGui-only. Their Qt implementations are documented in the following
sections, so this is historical status rather than an outstanding gap.

### Part 11, third batch: native navmesh baking

**View → Navigation…** bakes a Recast navmesh into the editor-owned navigation
system. It exposes the agent settings (cell size/height, radius, height, max
climb, max slope), gathers the same eligible static geometry as the legacy
window (terrain surfaces, static meshes with their model dependencies, and
box colliders), bakes synchronously, stores the static-geometry signature and
saves the result to `Settings/Navigation_<hash>.json`. The bake is reused by
gameplay: while Play runs, the navigation system advances with the frame so
agents can path against the baked mesh. Reopening the dialog reloads the saved
bake and reports whether it is stale for the current static geometry; **Clear
navmesh** removes the file and the in-memory mesh.

Historical status after this batch: the Profiler/memory tools, River curve
editor and animation timeline/curve editor were still pending. Later follow-ups
below document their native Qt implementations; memory coverage remains paused.

### Part 8/10 follow-up: gameplay picking, asset icons, clip editing and river curves

**Gameplay picking.** While Play runs, the entity under the gameplay cursor is
posted to scripts every frame (centre of the view while the cursor is captured)
along with the left button press/release edges, matching the legacy editor's
`scriptMousePick` behaviour.

**Component gizmo icons.** The viewport draws the legacy editor's fixed
component artwork (`data/editor/gizmos/*.png`: camera, lights, audio, particle
system, animator, rigid body, vehicle, raycast, terrain, timer, navigation…)
at the owning component's world position, sorted back to front. The icon comes
from the component the Inspector lists first, empty parents inherit the first
supported descendant's icon at that component's position, overlapping copies of
one inherited icon are coalesced, and inactive sources are dimmed. The particle
system keeps its drawn gold sparkle and missing artwork falls back to the
lettered disc, as in the legacy viewport. These are editor icons, not asset
thumbnails. **Editor preferences** has *Component icons*, *Component icons in
Game view*, *Icon size* and *Icon opacity*; the model viewer, the clip preview
and the detached Game window do not draw them.

**Selected-object debug overlays.** While editing, the viewport draws the
selected object's green collider (a mesh collider follows the object's model
unless an explicit collision asset is set), vehicle wheels, decal projector
box, raycast, audio-source range and camera frustum with the production
renderer's debug passes. **Editor preferences → Always show colliders** draws
every other object's collider faintly, and *Raycast line thickness* sets the
selected raycast's width. **View → Show Game colliders** is a session toggle
that draws every collider over the game view while Play runs (the legacy
Debug menu's option). A malformed collider is reported in the Console without
discarding the frame.

**Navmesh display.** **View → Show navmesh** draws the level's baked
navigation mesh (world-space line edges) over the scene while editing; it is
switched on automatically after a bake, like the legacy Navigation window's
*Show navmesh in Scene*.

**Particle preview.** Selecting an object with a `ParticleSystem` shows a
**Particle preview** panel in the viewport's bottom-right corner with
Play/Pause/Resume, Stop, Restart, a playback-speed control, the elapsed time
and the live/max particle counts. While Play is not running, the editor steps
the selected emitter at that speed (a system with *play on awake* starts by
itself); other emitters stay cleared, as in the legacy editor. Playback state
is runtime data: previewing never marks the document dirty. The preview has no
physics scene, so previewed particles do not collide; they do during Play.

**Scene orientation widget.** The top-right corner of the viewport has the
legacy scene gizmo: six axis endpoints sorted back to front (positive axes
coloured and labelled X/Y/Z, negative ones grey) around a centre cube, with
the projection named below. Dragging it orbits, clicking an axis aligns the
editor camera to that axis and clicking the centre cube switches the
editor-only camera between perspective and orthographic; it stays out of
Play frames and scene `Camera` components.

**Help menu and frame rate.** A **Help** menu opens the built manual
(`docs/index.html` next to the executable or the engine data, else the
documentation source on GitHub), the Luau script reference, the project's
GitHub page and an **About LegacyEngine** box with the engine version.
**View → Show FPS** adds a status-bar frame-rate readout: the editor
viewport repaints on demand, so it shows the game's rate while Play runs.

**Separate Game window.** The **Game** menu has a checkable **Separate Game
window** option (set it before Play, or switch while Play runs): Play then
opens the game in its own window while the editor viewport keeps its editing
controls and its editor camera. The detached window's view takes over the game
camera, the gameplay cursor capture (click to capture, Esc releases, script
`mouseLock` requests) and keyboard input; F5/F6/F7 still mean Play/Pause/Stop
inside it, F11 or Alt+Enter toggles fullscreen, and closing the window stops
Play instead of discarding the session (the legacy editor requested a quit
there). The Profiler attributes the frame to whichever view renders the game.
Clearing the option or stopping Play closes the window and returns Play to the
editor viewport. Later builds open Play in the editor's **Game** tab instead;
see [Reference layout](#reference-layout) below.

**Asset icons.** The Assets dock now draws a fixed type glyph per extension —
material, texture, prefab, model, animation, controller, script, level, terrain,
audio and JSON — instead of generic file icons. These are static drawn glyphs,
not generated thumbnails, so no preview work happens for project assets.

**Animation clip editor.** Double-clicking a `.leanim` asset opens a native clip
editor: clip duration, the source model reference, the track list (target object
and animated property, chosen from the engine's property allowlist) and each
track's keys (time plus the value lanes for that property). Tracks and keys can
be added, removed and sorted by time. Save goes through the engine's
`saveAnimationClip`, so the file stays interchangeable with the legacy editor.

**Timeline and curve canvas.** The clip editor now has a transport row (Play /
Pause, Loop, Curves, Fit, playhead time and the sampled value of the selected
track at the playhead) and a timeline canvas above the tables:

- **Dope sheet.** One lane per track with the target and property in the header
  and a diamond per key at its time. Click a key to select it (the key table
  follows), drag it horizontally to change its time (clamped to the clip
  duration; the track is re-sorted when the drag ends), click a lane to select
  the track, double-click a lane to add a key at that time with the value the
  curve already has there, and press Delete or use the key's context menu to
  remove it. Arrow keys nudge the selected key by one frame (1/60 s; ten frames
  with Shift).
- **Curves.** The selected track's value curves, one coloured line per lane
  (X/Y/Z/W), auto-ranged to the track's keys with the range shown in the
  header. Keys are drawn on every lane and can be selected and dragged there
  as well.
- **Navigation.** The ruler scrubs the playhead; the mouse wheel zooms the time
  axis around the pointer, double-clicking the ruler or **Fit** fits the clip
  duration to the width. Playback advances the playhead in real time and loops
  or stops at the end.

**3D preview.** The right side of the clip editor previews the clip with the
production renderer on an isolated copy, so scrubbing never changes the scene,
runs scripts or steps physics:

- A clip that references a model is previewed on that model (built like the
  model viewer builds it) with the clip's model animation sampled at the
  playhead.
- A transform clip is previewed on a copy of the object that was selected in
  the scene when the clip was opened; its tracks are applied to that copy at
  the playhead, so child paths resolve exactly as they will at runtime. Without
  a selection the panel says what to do instead of showing an empty scene.
- The pose follows the playhead while scrubbing and playing, and updates as
  keys are dragged, added, removed or edited. **Frame** fits the untouched
  subject; **Show unanimated pose** displays the subject without the clip for
  comparison. In this isolated preview, Alt+left-drag orbits, right-drag
  free-looks, middle-drag pans and the wheel zooms.

**Scene authoring and key clipboard.** **Capture key from Scene** reads the
current value of the opened scene selection (or the track's child target path)
and inserts/replaces a key at the playhead without applying the preview to the
scene. **Copy key** and **Copy track keys** place value-owned keys on a
session-wide clipboard; **Paste at playhead** accepts only a track with the same
property, preserves relative timing for track copies, replaces matching times,
keeps other keys and extends the clip when needed. Ctrl+C/Ctrl+V work while the
timeline has focus; the buttons remain available from the tables. **Assign to
scene selection** assigns the open clip and Loop setting to the object selected
when the editor opened as one scene Undo step. Scene-facing actions are blocked
during Play.

**Animator state graph.** The Animator controller dialog now opens on a
**Graph** tab with the legacy state-machine canvas next to the States,
Transitions and Parameters tables:

- States are nodes at persisted graph coordinates (the `x`/`y` stored in the
  controller). Drag a node to arrange the graph; the entry state is orange and
  the state currently playing on the edited object — while Play runs behind the
  dialog — is green.
- Transitions are arrows between node boundaries (self-loops leave and return
  above the node; opposing directions get separate lanes) and the entry state is
  connected from the green **Entry** pseudo-node. Click an arrow to select its
  transition; the dialog switches to the Transitions tab for its fade, exit
  time and conditions.
- Right-click a state for **Create transition** (then click the target state;
  the pending link follows the pointer) or **Set as entry**. Right-click the
  background to add a state at that position, link from the blue **Any State**
  pseudo-node, unselect, reset the view or cancel a pending transition.
- On the state-graph canvas, the mouse wheel zooms around the pointer;
  middle-drag or Alt+right-drag pans (separate from Scene viewport navigation).

Selecting a row in the States or Transitions table highlights the matching node
or arrow, and selecting on the canvas selects the table row. The clip picker
now filters for the project's `.leanim` clips.

**River curve editing.** A River component can now enable **Edit curve in
viewport** in the Inspector (the flag is stored with the component). The
viewport draws the curve through the engine's river interpolation and a handle
on every control point: left-drag moves a point on a camera-facing plane,
Shift-click inserts a point after the nearest one, and right-click deletes a
point (two points are always kept). Right-drag remains free-look—even if it
starts on a River handle. Each edit gesture is recorded as one Undo entry.

**Light range handles.** Selecting a light draws the legacy editor's light
handles in the viewport: a point light shows its range sphere as three rings
with a range handle on every axis, a spot light shows the range sphere and the
outer cone with a range handle and a cone-radius handle, and a sun shows a
direction arrow with a single aim handle. Left-dragging a range handle edits
the light's `range`, dragging the spot's cone handle edits `outerAngle` (never
below `innerAngle` or above 85 degrees), and dragging the sun's handle aims the
light at the geometry under the cursor. Handles grow when hovered and show a
hint label. The gesture uses the same Undo and Inspector live-update path as
the transform gizmo: one commit at press, one at release, and the Inspector's
component draft reloads when the drag ends (an unapplied draft is kept).

**Level transitions in Play.** Script level requests (`loadLevel`,
`unloadLevel`, next and previous) now complete in the Qt editor. The level
system prepares the target level on a worker; every Play frame polls it and the
production renderer uploads the level's GPU dependencies through the scene
view's context before publication. On publication the Play scene is replaced by
the new level, scripting restarts for it and receives `onLevelLoaded` (or
`onLevelFailedToLoad` for a failed request, which is also logged in the
Console), preloaded audio and animation clips are published, and the Hierarchy,
Inspector and Undo history reset for the new scene. Play transitions are never
written to `Levels/levels.json`: Stop restores the level the editor started
from, exactly as it restores the scene snapshot.

Because the Play scene may now be a different level than the one open in the
editor, authoring refuses to run until Play is stopped: Save (autosave skips
silently), Save project copy and Export game log a message instead of reading
the Play scene, and opening a scene or closing the project stops Play first so
Stop cannot restore an old snapshot over the newly opened document.

### Profiler and memory

**View → Profiler** opens a native dock with the legacy profiler's content:

- **Frame timing.** A rolling chart and a per-subsystem table (last, average,
  peak and share of the frame) fed by the engine's `FrameProfiler`. A Play frame
  runs from one frame timer to the next: *Events / input* is the level polling
  and input hand-off, *Game* the script step, with *Physics*, *Animation*,
  *Hierarchy*, *Camera updates* and *Audio* scoped inside it; *Scene render +
  gizmos* is measured in the scene view's paint (the renderer's nested light,
  skybox and surface rows report through the same profiler) and *Present /
  vsync wait* is the time between a paint and the next frame tick. Outside Play
  every repaint is one frame, so the chart shows render cost per repaint.
  Values are CPU wall time including driver calls, not GPU execution time.
- **Process.** Process CPU and resident RAM, and device-wide GPU memory when the
  driver exposes `GL_NVX_gpu_memory_info`.
- **Memory breakdown.** The engine's accounting-only estimates: visual poses
  and mesh BVH counters, shared cache CPU/GPU totals per owner, scene component
  pools, Undo/redo storage, audio PCM, collider visualization, mesh vertex
  buffers, material textures, shadow atlas, model runtime data, the low-memory
  core totals, world level roots and streaming work. These overlap process
  RAM and must not be added to it.
- **CDLOD terrain.** The `cdlodEnabled` / `cdlodTimers` flags and the terrain
  counters (nodes tested, subtree rejects, visible nodes, instances, draws and
  the asynchronous GPU time when enabled).
- **Resident RAM details.** An explicit capture of the process page mappings
  (RSS, private, shared, PSS, swap) with a name filter and a report saved next
  to the engine log; capture is manual or every five seconds while the group is
  open.
- **Detailed diagnostic logging.** The resource lifecycle logging switch and
  the log directory.

Sampling is read-only for the scene; it only toggles the two terrain flags and
the diagnostic switch, exactly like the legacy window.

Still ImGui-only: the legacy theme catalogue (the Qt editor has its own three
styles in **Editor preferences**). Discord RPC is already available to scripts
during Qt Play through the shared Luau runtime; only the settings dialog
differs (it is modal instead of a window).

## Parity follow-up: gizmo icons, debug overlays, Help, FPS, orientation widget

- **Component gizmo icons.** The viewport draws the legacy component icons
  (`data/editor/gizmos`) for lights, cameras, colliders, audio, particles,
  raycast and other components, inheriting the parent's icon when an object has
  none, sorted by depth and dimmed on inactive objects. **Editor preferences**
  has *Component icons*, *Component icons in Game view*, *Icon size* and
  *Icon opacity*.
- **Debug overlays.** **View → Always show colliders** draws every collider
  faintly while editing; the selected object's vehicle, collider, decal
  projector, raycast, audio and camera shapes are drawn as well. **View → Show
  Game colliders** draws all colliders during Play. *Raycast line thickness*
  is a saved preference.
- **Help and FPS.** The **Help** menu opens the documentation and the Luau
  script reference (built manual beside the executable, engine data or GitHub)
  and an **About** box with the engine version. **View → Show FPS** adds a
  frame-rate readout to the status bar.
- **Orientation widget.** The top-right corner of the viewport shows the six
  axis ends; click one to snap the editor camera to that axis, click the centre
  to toggle orthographic view, drag to orbit.

## Parity follow-up: particle preview, navmesh display, camera preview, themes, autocomplete, prefab mode

**Particle preview.** Selecting an object with a `ParticleSystem` shows a
**Particle preview** panel in the viewport's bottom-right corner with
Play/Pause/Resume, Stop, Restart, a playback-speed control, the elapsed time
and the live/max particle counts. While Play is not running, the editor steps
the selected emitter at that speed (a system with *play on awake* starts by
itself); other emitters stay cleared, as in the legacy editor. Playback state
is runtime data: previewing never marks the document dirty. The preview has no
physics scene, so previewed particles do not collide; they do during Play.

**Navmesh display.** **View → Show navmesh** draws the level's baked
navigation mesh (world-space line edges) over the scene while editing; it is
switched on automatically after a bake, like the legacy Navigation window's
*Show navmesh in Scene*.

**Camera preview.** While editing, selecting an object with a `Camera` shows
its view as a picture-in-picture in the viewport's bottom-left corner, with
its `CameraEffects`, exactly as the game would render it. **Editor
preferences → Camera preview of the selected camera** switches it off.

**Theme catalogue.** **Editor preferences → Theme** now also lists the legacy
community palettes — *Purple Comfy*, *Rounded Visual Studio*, *Classic Steam*,
*Comfortable Dark Cyan* and *Dark Red* — beside the Qt Light, Dark and system
styles, and custom themes in the legacy `.toml` format found in `Themes/` next
to the executable's engine data or in the working directory. A custom theme is
selected as *Custom: name* and remembered by file; its colours are applied to
the editor's widgets through a Qt style sheet, and colour or style keys the
legacy format does not know are reported in the preferences dialog. Colours
without a Qt widget counterpart are accepted and ignored.

**Keyboard shortcuts.** A shortcut audit against the legacy editor added the
missing ones: **Delete** removes the selection while the Scene or the Hierarchy
has focus (text fields keep the key for editing), **Ctrl+P** opens *Set parent /
detach selection…* and **Ctrl+Shift+Z** redoes beside **Ctrl+Y**. Already
present: **W/E/R** tools, **X** world/local space, **F** focus, **F5/F6/F7**
Play/Pause/Stop (**F7** checks the script inside the script editor),
**Ctrl+Z/Y/D/C/V/O/S**, **Ctrl+Shift+S** and **Esc**.

**Script autocomplete.** The Luau script editor completes what is typed: the
engine API (globals, callbacks and types from `data/luau-api.json`), members
after `.` or `:` from the Luau type definitions, the exported types and
functions of the project's own scripts and the variables in the open file.
Choose with **↑/↓**, accept with **Enter** or **Tab**, close with **Esc**.

**Prefab mode.** The context menu of a `.prefab` asset has **Edit prefab…**.
The level is parked and the Hierarchy, Scene, Inspector, Undo and Create menu
edit the prefab alone; the window title reads `Prefab: <asset>`. Objects
created, pasted or placed while editing join the prefab's root. **Save
(Ctrl+S)** becomes **Save prefab**: it writes the asset and refreshes its
instances in the parked level (save the level to keep those updates). **File →
Exit prefab mode** returns to the level with its selection, camera and Undo
history; unsaved prefab edits are confirmed first. Project files, other
scenes, Play, baking and export wait until prefab mode ends, as in the legacy
editor.

## Startup crash after the Profiler dock

`LegacyEngineQt` built from the commits between the native Profiler dock
(`5f752cd`) and its fix (`b917802`), which include `main` at the merge
`b6752abd`, crashed with a segmentation fault before its window appeared. The
Profiler change had replaced the line that constructed the Levels panel, so the
editor assigned the panel's callbacks through a null pointer while building its
window. The construction is restored, and no other widget is used before it is
created.

Validation was the Linux Qt crash diagnostic in CI (software OpenGL): a plain
start keeps running, and `--smoke-check` reports rendering, hierarchy selection,
transform editing, undo/redo, save/load, context recreation and framebuffer
readback as passed. The Windows Qt workflow builds and packages the same source
but does not launch the editor. A real GPU driver, Wayland session and an
existing settings file were not exercised.

## Crash diagnostic

A manual dispatch of `linux-qt.yml` with the **diagnostic** input builds the
editor with symbols and runs it twice under gdb on a virtual display: a plain
start, which must still be running after 90 seconds, and `--smoke-check`, which
must exit 0 after printing `QT_SMOKE: PASS`. The job fails on a crash, when the
plain start stops early or when the smoke check does not pass, and publishes the
stack frames and a summary of each run as job annotations, which can be read
where the raw job log cannot be downloaded. Like the smoke test input it needs
explicit user authorization and is never started by a push or pull request.

For a local backtrace of a crashing build:

```
gdb -q -batch -ex run -ex 'thread apply all bt 40' --args ./build-qt/LegacyEngineQt
```

## Reference layout

The editor window follows the arrangement of the reference editor (Unity
2019.4):

- A single-row toolbar holds the scene tools, then **Play**, **Pause** and
  **Stop** in the middle, and a **Layout** menu at the right end.
- **Hierarchy** fills the left side above the **Project** panel. **Levels** is a
  tab of the Hierarchy.
- **Scene** and **Game** are two tabs in the middle.
- The unified **Inspector** fills the right side above the **Project** panel.
  Object name and Transform controls sit above the component authoring form;
  **Terrain** is an additional Inspector tab.
- The **Project** panel spans the full width of the window, under the Hierarchy,
  the Scene/Game tabs and the Inspector. The folder tree is on its left; on its
  right the chosen folder's assets appear as icons, with the path and a search
  field above them. **Console** and **Profiler** are its other tabs.

Tabs are drawn along the top edge of each panel. Every divider between the
panels is draggable, and so is the one between the folder tree and the asset
icons. The panels can be hidden from the **View** menu or the **Layout** menu,
and **Reset layout** in either returns to the arrangement above.

**Project search.** Typing in the search field hides the assets of the current
folder whose names do not contain the text; clearing it shows them all again.
**Ctrl+F** in the Project panel moves the keyboard focus to the field.

**Game tab.** While no game runs, the Game tab shows what the active camera of
the scene sees, or the Scene view's camera when the scene has no camera, with a
line explaining which it is. It takes no input while editing. The **Game** menu
chooses where Play shows the game: in the **Game** tab (the default), in the
Scene viewport as in the legacy editor, or in the separate Game window
described above. The choice is remembered, and stopping Play returns to the tab
that was open before.

**Resizing.** The window opens on four fifths of the desktop's width and nine
tenths of its height, and never smaller than 1024x680. It can be made smaller
down to the minimum the panels need (about 800x520) and larger or maximized at
will. The Hierarchy and the Inspector keep their width at every window size, so
the Scene/Game tabs take the width the window gains or loses. The Project panel
keeps its height as well, until the Scene view has shrunk to its own minimum;
below that the Project panel gives up height too, and the Hierarchy and the
Inspector end at the Project panel's top edge at every size. Space the window gains back
goes to the Scene view, so a panel that had shrunk stays smaller until its
divider is dragged or **Reset layout** is used. The Inspector is never narrower
than 250 px, so its fields stay readable. A dragged divider keeps its place
while the window is resized.

**Keyboard and screen readers.** Every menu has a mnemonic, and the View menu
shows or hides each panel. The toolbar's commands have tooltips naming their
shortcuts, and the panels, views and fields carry names for screen readers. In
the Project panel, Enter opens the current asset or folder and Alt+Up goes to
the parent folder. Both act only while the panel has the focus, so Enter still
belongs to a button or a text field that has it. Tab and Shift+Tab move through
the controls, the arrow keys move within lists and tab bars, and Ctrl+Tab and
Ctrl+Shift+Tab switch the Scene and Game tabs. The smoke check ends with an
audit that lists the controls taking input or focus without an accessible
name, text, buddy label, title or tooltip; the window it checks has none.
Screen readers themselves (NVDA on Windows and Orca on Linux) and a
high-contrast theme have not been tried with the editor yet.

The window position and the arrangement are saved when the editor closes. A
saved position is used only while the whole window lies on a connected screen;
one saved on a larger or removed monitor is replaced by the default position.
An arrangement saved by a build with the previous panel layout is not restored;
the editor opens with the arrangement above and saves this one on exit.
