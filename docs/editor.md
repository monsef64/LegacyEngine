# Editor workflow

Use File for project/level operations and game export; Edit for undo/redo and
object copy/duplicate operations; Create or the Hierarchy context menu for native
objects; Windows for panel visibility/reset; Project for input, layers and rendering.
Editor Settings contains themes, grid and file-picker preferences. Zenity is the
default file picker, with ImGui available as an alternative/fallback.

## Frontend selection

ImGui remains the default editor frontend. Choose **File → Use CEGUI Frontend**
to switch its menu bar and toolbar to CEGUI, or launch directly with
`./LegacyEngine --cegui`. The CEGUI toolbar's **ImGui** button returns to the
default frontend. The existing editor panels, picker, and loading overlay remain
ImGui-backed in both modes, so both menu/toolbar frontends route to the same full
set of editor tools and commands.

The default CEGUI shell is `data/cegui/layouts/LegacyEngine.layout`. Set
`LEGACYENGINE_CEGUI_LAYOUT` to an absolute CEGUI `.layout` file, or a filename
relative to `data/cegui/layouts/`, to use a custom native layout. The layout may
provide `main.root`, `main.menubar` (`TaharezLook/Menubar`), and `main.toolbar`
containers. Named toolbar buttons can be repositioned/resized in the layout using
`toolbar.play`, `toolbar.pause`, `toolbar.stop`, `toolbar.undo`, `toolbar.redo`,
`toolbar.separate-game`, `toolbar.fullscreen`, and `toolbar.return-imgui`. Missing
containers or buttons use the generated defaults; menu items remain connected to
the shared editor command router.

Floating windows drag only from title bars. The default dock layout places Hierarchy
left, Inspector right, Scene/Game in the center and Assets/Console below. Console
is read-only and supports Clear/Copy. The integrated code editor is an authoring
panel, separate from the Console and gameplay UI.

Create `.luau` assets in Assets (new templates use ordinary global assignments
for Inspector fields), double-click to edit, then attach via Add Component >
Luau Script and its asset picker. The Assets context action can attach a selected
`.luau` asset to the selected object. See [Learn Luau](learn-luau.md).

Scene navigation: hold **right mouse** to look and move with WASD/QE. The cursor
is hidden during look and restored on release or focus loss. Shift moves faster;
Wheel while looking/moving adjusts normal freecam speed; Shift+wheel tunes the
boost multiplier. When not looking/moving, vertical wheel zooms and horizontal
wheel pans. **Alt+left-drag** orbits around the selected object's world position,
controlled by mouse movement. Outside right-mouse look, **W/E/R** in Scene select
Move/Rotate/Scale. Ctrl/Super block navigation; Alt is reserved for orbit. Escape does not quit.
F5 starts Play, F6 pauses/resumes, F7 stops. Play-time changes are discarded on Stop.

## Focus the selected object

Select a GameObject in Hierarchy or Scene and press **F** while either panel is
focused to frame it in the Scene camera. Viewing direction is preserved; camera
distance adapts to object scale/collider bounds and the viewport's aspect ratio.
This affects the editor camera only, not the Game camera. It is disabled while
playing, typing, dragging a widget, navigating with RMB, or using Ctrl/Alt/GUI.
Objects without a Transform are ignored.

## Creation and gizmos

**Create → Shape → Plane** (also in the Hierarchy context menu) creates a lit,
UV-mapped 16×16 XZ plane with a thin static box collider. Its size can be changed
with Transform scale; it has no RigidBody by default. **Create → Rendering → Skybox** creates
a GameObject with a Skybox component, ready for six textures or an HDR panorama.
MeshRenderer's mesh dropdown and `mesh.mesh = "Plane"` also support planes.

Selecting a camera shows a white wire view frustum, driven by FOV, aspect,
orthographic size and near/far clip values, pointing down local -Z. Camera
body/lens icons and these lines are Scene-only, unlit and never shadow casters;
they never appear in Game. Like the audio-range sphere, camera gizmos use world
units rather than inheriting arbitrary object scale.

Assets is the selected bottom tab on startup. **Console**
remain available from the window menu. File rename edits the base name and keeps
its original extension automatically; folder rename still edits the full name.

Right-click the Hierarchy level root and choose **Rename Level...** to rename
both the saved level and its registry entry (outside Play). The root remains
nonmovable and cannot be parented.

Creation menus group **Audio Source** under **Audio**, and **Skybox / Camera**
under **Rendering**. **Settings > Editor Settings > Always Show Colliders** shows
unselected Scene colliders in translucent green; the selected collider stays
bright green. **Debug > Show Game Colliders** controls the separate Game overlay.

Choose a theme under **Settings > Editor Settings > Theme**. Available themes:
**Midnight Blue**, **Light Theme**, **Purple Comfy**, **Rounded Visual Studio**,
**Classic Steam**, **Comfortable Dark Cyan**, and **Dark Red**. The choice persists
between launches. Midnight Blue uses rounded dark panels with blue accents; Light
Theme uses the Dear ImGui light palette, and the other five presets retain their
supplied colors with the editor's shared rounded control metrics.

## Reference layout and orientation gizmo

The default workspace follows the classic editor arrangement: Hierarchy at the
upper left, Scene and Game as central tabs, a full-height Inspector on the right,
and Assets/Console tabs across the bottom left and center. Assets
is initially selected. **Windows > Reset layout** restores this arrangement.
The updated default uses a new dockspace identifier so older saved layouts do
not hide the change; subsequent custom arrangements are still saved normally.

The Scene viewport's upper-right orientation gizmo shows colored X/Y/Z axes.
Click a colored axis endpoint to snap to the positive direction, or a pale
opposite endpoint to view from the negative direction. Drag within the gizmo to
orbit around the Scene camera's current pivot. Snapping preserves that pivot and
viewing distance, including stable straight-down/straight-up views. This is
Scene navigation only: it does not rotate selected objects or the Game camera.
Click the center cube to toggle **Ortho/Persp** for the level-editor camera.
Orthographic picking and transform gizmos follow the same projection; the view
keeps its pivot and apparent size when toggled. Scene Camera components are unchanged.

## Scene-only grid and file workflows

Spawn mode has been removed. Create objects using the main **Create** menu or
Hierarchy context menu; Scene clicks select objects. New startup scenes no longer
contain a Grid GameObject or a checkerboard ground plane. Existing authored scene
objects are not silently removed when opening an older project.

The grid is an engine-owned Scene overlay, absent from Hierarchy, Game rendering,
physics, saved scene content and scripts. In **Settings > Editor Settings > Scene
Grid**, adjust visibility, XZ/XY/YZ plane, X/Y/Z position, cell count, spacing and
color. These preferences persist with editor settings. User-created planes remain
available through Create.

ImGui conflict highlighting and red recovery tooltips are disabled in the engine
viewport. Recoverable UI errors are still sent to the engine log rather than
silently discarded.

## Settings history and Play destination

Editor preferences (including theme and Scene grid), rendering VSync and project
input bindings participate in Undo/Redo in Edit mode. Settings actions log to the
Console, including undo and redo. Slider gestures are grouped on release. Level
New/Save actions live only in the File menu; Project > Levels selects levels.

Play selects/focuses Game, even when its tab was hidden. Enable **Separate Game
window** beside the playback controls before Play to render into an additional
resizable native window. It shares the running world, pauses with Pause, and
closes on Stop. Closing that window returns to the docked Game view without
stopping Play. Keyboard/mouse input follows the focused Game window.

The title reads `LevelName* - ProjectName - Linux` (or `Windows`); the asterisk
marks unsaved scene changes. Asset browsing lists folders first, then files, with
folder names only; import, script creation and folder creation use right-aligned
icons. Materials display a lit sphere thumbnail (color, albedo, specular) and a
larger rendered sphere preview on hover. Grid icons are lightweight approximate
previews, not a full renderer/normal-map preview.

GameObject **Active** in Inspector controls local activity. Disabled parents
also disable their children; reactivating a parent preserves each child's local
setting. Inactive objects are hidden from rendering/shadows, removed from
physics, silent, and do not run attached scripts, mouse callbacks, custom event
listeners or wait timers. They remain selectable in Hierarchy and persist in
scene saves and Undo/Redo.

## Prefab and Scene workspace changes

[Prefab assets](prefabs.md) open an isolated Prefab Window; linked hierarchy
objects are blue. Clicking unused space in Hierarchy clears selection.
Move/Rotate/Scale controls now sit in their own bar directly below the Scene tab,
above the viewport image: the bar is not part of camera rendering or picking.
Asset icons reserve explicit pixel space and textures offer large hover previews.

### Copy and paste component values

Right-click a component header (expanded or collapsed) and choose **Copy values**.
Right-click the matching component on another GameObject and choose **Paste values**
to replace all its values. Paste is disabled for different component types or an
empty clipboard. The target must already have that component; other components,
object identity, activity and parenting are unchanged. Paste supports Undo/Redo.

### Hierarchy groups and folding

Click a row for primary selection, Ctrl-click to add/remove rows, or Shift-click
to select a visible range. The primary row drives Inspector and the transform gizmo.
Delete removes selected roots and their subtrees; Unparent and drag/drop operate
on selected roots, without processing selected descendants twice. Drop on another
object to parent the group, or on blank Hierarchy space / the level root to unparent
while preserving world poses. Cyclic group reparenting is rejected. Arrows beside
parents fold/unfold their children; search temporarily reveals matching descendants.
With multiple objects selected, Inspector exposes shared **Active**, **Static**, **Layer**,
and local **Position / Rotation / Scale** controls. Values initially show the primary
object; editing an axis assigns that axis to every selected object without overwriting
their other axes. Parent/child selections retain local-space semantics. Select one
object for component-specific properties. Gizmo transforms still affect only the primary.
Batch Inspector edits participate in normal undo and Play-mode rollback.

Scene transform and playback toolbars do not scroll. Asset navigation uses an
up-arrow button (hover for “Up one folder”). Create menus include Character
Controller and FPS Camera; see [first-person setup](first-person.md).

### Inspector order and filtered asset menus

Material, texture, cubemap/HDR, audio and script slots open filtered popup menus
showing only supported files, grouped into their Assets folder hierarchy. Exported
asset slots use the same picker. Drag/drop and None clearing remain available.
Character ability toggles are horizontal without the old debug-state text.
Audio range visualization uses three simple wire circles, without changing its
actual hearing range. See [physics queries](physics-queries.md) for trigger and
Raycast Inspector settings and Project layer management.

### Camera previews and material assets

Selecting a GameObject with a Camera displays a small live preview in the
bottom-right of Scene. It uses that camera without activating it or changing
its saved settings; it renders only while Scene and the selected camera are
available. New primitives start white (existing object colors are unchanged).

Select a `.mat` asset in Assets to edit its shader, color, textures, normal-map
settings, UV tiling and specular in Inspector. Changes save directly to the
shared asset, affecting every object that uses it. Select another object to
return to its component Inspector.

File labels hide extensions and truncate names longer than twelve characters
with `...`; folder names are never shortened. Labels are centered in grid view
and left-aligned in list view. Hover an item for 1.5 seconds to see its
full name and type with a large preview: textures, rendered model/mesh geometry,
material spheres, cubemaps, and static prefab geometry; scripts show an excerpt
and audio shows a waveform and duration (hovering does not start playback).
Models retain their part materials. Model import settings in Inspector also show
the rendered model. Preview scenes are isolated from the edited level and never
run scripts or physics. Rendered previews are cached until the selection, asset
file, project, or model import settings change; invalid assets show an error
instead. File content previews are bounded. Paths on disk are unchanged.
The Scene viewport has no scrollbars; mouse-wheel viewport navigation is unchanged.
The default dock layout places Prefab Window below Hierarchy. When the separate
Game window is open, the embedded Game viewport is not displayed or rendered.

The Assets spacing slider sits left of the view-mode buttons. It changes grid
cell spacing only and is disabled in list view. Inspector's header displays the
object name, layer and unlabeled Active checkbox on a single row. Scene editing
always uses freecam controls; the old toolbar toggle has been removed (Game
FPSCamera movement settings are unchanged). Layers and Engine Settings are available
directly from Project, without a Project Settings submenu.

See [static 3D model import](models.md) for supported format choices, baked model
assets, model placement and the current static-only limitations.

The Inspector no longer has a Parent dropdown; drag objects in Hierarchy to
change their parent or use its unparent action. For the separate Game window,
press **F11** or **Alt+Enter** while it has focus to toggle desktop fullscreen.
The editor toolbar also provides **Fullscreen Game / Windowed Game** while that
window is open. These shortcuts are reserved for window control and are not
forwarded to gameplay. Repeated key-down events do not toggle repeatedly.

Asset import offers **Files / Models** and **Folder (keep structure)...**.
The Assets toolbar also has a direct **Folder...** button; the folder picker
accepts multiple selections.
Imports and OS drops go into the current Assets folder. Clicking a model opens
its shared import-scale settings in Inspector; see [models](models.md) for
multiple mesh/material support and static triangle-mesh collision geometry. Instantiation
creates a named empty model root with mesh children.

After deselecting an object, **Alt+left-drag** still orbits its last remembered
position. Right-drag free-look and the existing camera navigation remain available.

Inspector's **Create Material** button and material-slot context action first
open a naming popup. Enter a filename (the `.mat` suffix is optional), then
choose **Create** or press Enter. **Cancel** / Escape creates nothing. Invalid
filenames and existing names are rejected without overwriting assets. Successful
creation saves the material in Assets and assigns it to the MeshRenderer.

## Autosave, safe exit, and project cleanup

Editor Settings includes **Autosave delay (seconds)** (default 120; 0 disables).
Autosave starts only after the project has a disk path, saves dirty edit-mode
content, and pauses during Play, prefab editing, gestures, and file dialogs.
Failures leave the project open and report the save error.

Closing the engine, File > Quit, and Alt+F4 use the same exit flow. Play mode is
stopped/restored first. Unsaved projects offer **Save / Discard / Cancel**; saved,
unchanged projects exit without that dialog. Canceling Save As or a failed save
does not exit. Pending dialogs/transitions and prefab editing must be finished first.

**Project > Fix Project** rewrites the current project and saved `.level`/`.prefab`
assets using the current supported schema, dropping retired component fields.
It preserves `.before-fix.bak` copies before rewriting. It does not guess how to
repair corrupt files or unsupported future formats. Review backups before deleting.

Assets has a case-insensitive search field (searches recursively within the current
folder). Inspector asset buttons open a separate searchable selection window,
filtered to matching types. Model thumbnails are fixed-size and cached, with
bounded per-frame generation. Separate Game windows also show FPS when enabled.
Scene free-look and game cursor locking use relative mode plus window capture and
viewport confinement; releasing capture or losing focus restores the pointer.

## Project backups

**Project > Backup** first saves the current project, then writes a ZIP of the
entire project directory, including assets, settings, and empty folders, to
`Backups/ProjectName_Backup_YYYY-MM-DD_HH-MM-SS.zip`. The root `Backups` folder
is excluded to avoid recursively archiving older backups. Repeated backups in
the same second get a numbered suffix. Save the project to disk first; Backup
is disabled during Play, prefab editing, and pending editor operations.

Backups use portable, uncompressed ZIP entries and stream files instead of
loading the project into memory. Symbolic links and unsupported filesystem
entries are rejected. This implementation supports ZIP32 archives (less than
4 GiB total and at most 65,534 entries); larger projects report an error rather
than producing a truncated archive. Failed writes remove the partial ZIP.
The Project menu shows the last successful backup path on hover.

## Collider face handles

Select an object with a **Box collider** to see a dot at the center of each face
in Scene. Drag a dot along that face's axis to change the collider Size and
Center while the opposite face stays fixed. Rotation, nonuniform scale, and
mirrored Transform scales are respected; resizing never scales the visible mesh.
Face resizing is grouped into one Undo/Redo operation per drag. Release the mouse
to finish; the minimum local size is 0.001. Orbit the camera if a face's axis is
pointing directly toward the camera and cannot be dragged reliably.

Sphere/Capsule/Cone dimensions remain editable in Inspector. Mesh colliders use
their source triangles, so box-face resizing does not apply to them.

Collider drag fixes: Scene transformation and collider-face gestures remain enabled
while dragging; Undo and unrelated editing commands stay disabled until release.
Mesh colliders automatically follow the same object's rendered `.lemesh` model
when no explicit source is chosen. Their overlay shows the actual simplified
triangles (not a cube). Without either model source, the collider is disabled
with a diagnostic rather than silently substituting box geometry. Mesh scale
handles allow independent X/Y/Z scaling; uniform scale remains for round shapes.

**Friction** and **Bounciness** are contact-surface properties on Collider, so
static floors and walls can have different materials without a RigidBody.
RigidBody owns mass, gravity, and linear/angular damping, not surface material.

## Transform snapping and pivot placement

The Scene toolbar has a right-aligned **Snap** increment, initially **0.50**.
Its minus/plus controls change by **0.25**, with a minimum of **0.25**. Hold
**Ctrl** while dragging a transform gizmo to snap; release Ctrl for free dragging.
Move uses scene units and Scale uses scale increments. Rotate has a separate
**Snap (deg)** step, default **15 degrees**, adjustable from 1 to 180 degrees.
Hold Ctrl while dragging a rotation ring to use angular snapping; it does not
change the Move/Scale snap step.
Collider face handles are independent of transform snapping. Narrow Scene panels
use a second toolbar row so the pivot and snap controls remain accessible.

Choose **Origin** or **Center** next to World/Local. Origin uses the selected
object's Transform position. Center uses the combined world-space mesh bounds
of that object and all descendants, including imported model parts; groups with
no meshes use their children's positions. Rotation and scaling operate about
that center, and translation moves the group without changing the model's baked
origin. The center is held fixed relative to the object throughout a gesture to
avoid drift. This is a gizmo-pivot setting, not a permanent mesh-origin edit.

Third-party licenses ship under **data/license/**; see its README for the source
versions, nested dependency notices, and the refresh command.

## Terrain foliage and mesh workflow

The Terrain component has separate Grass and Trees painting tabs, including GPU-instanced
placements and five generated grass test cutouts. New imported models use `.mesh`,
with `.lemesh` backward compatibility. See the
[terrain foliage and mesh guide](../docs/manual/terrain-foliage-and-mesh-assets.md)
(repository) for usage, limits and manual checks.

### Alphabetical creation/component menus

The **Create** menu (including Hierarchy context menus) and Inspector **Add
Component** menu are alphabetical, including their submenus. Categories and
component names are retained. Hierarchy objects keep their existing entity order;
the earlier **A-Z Order** Hierarchy toggle has been removed. For Vehicle objects,
the context menu still offers **Create wheel meshes**; see [vehicles](vehicles.md).

### TPS, environment lighting and Scene interaction follow-up

See [Mesh LOD and baked occlusion](lod-and-occlusion.md) for the MeshRenderer
**Generate LODs** action and **Windows > Occlusion Culling** bake workflow.

### Sublime Text 4

The Animation clip player and cross-fades remain. The new controller-backed
[Animator state machine](animator.md) uses `.controller` assets and is available
through Add Component > Animator and Windows > Animator. Old removed
Animator/AnimatorSheet settings are not migrated into this new controller format.

### Focus suspension, primitives and terrain tabs

When neither the editor nor the external Game window has input focus, the main
loop stops simulation, scripting, rendering and autosave work and blocks waiting
for a window event. Audio output is suspended without resetting playback state.
Focus recovery resets frame timing so no catch-up simulation runs. A focused
external Game window continues normal gameplay. Input capture is released on focus
loss. Asset importing is an explicit exception: OS file/folder drops are accepted
while unfocused, and queued imports continue to completion. Pending imports use
a low-frequency timed event wait; an idle engine still blocks normally. ImGui
file pickers pause with the editor when unfocused. Thumbnail GPU updates wait until
rendering resumes. Gameplay, rendering, scripting and autosave remain suspended;
this is main-loop suspension, not unsafe suspension of every process thread.

New primitive shapes retain a Collider but no longer get a RigidBody automatically.
Add RigidBody explicitly when physics-driven movement is desired. Character and
vehicle presets still include their required physics components.
Sphere Transform scale is independently editable on X/Y/Z in the Inspector and
scale gizmo. Uniform spheres retain the exact sphere collider; non-uniform spheres
use a bounded convex ellipsoid approximation for collision. Collider wireframes
follow the ellipsoid dimensions. Existing objects are not automatically rescaled.

Terrain editing controls are embedded in the Terrain component in the Inspector;
there is no separate Terrain tools window or dock tab.

### Layer collision matrix

Open **Layers** from the existing editor settings/menu entry. Add named layers,
assign them to objects in the Inspector, then expand **Layer Collision Matrix**.
The scrollable triangular table contains each layer pair once. Checked means
physics collisions and trigger events are enabled; unchecked means the pair is
ignored. The diagonal controls collisions within the same layer. The rule applies
symmetrically, including terrain colliders and stationary trigger overlaps.

### Manual verification checklist

- Create cube/sphere/capsule/cone/plane; ensure no automatic RigidBody, then add one
  manually and verify physics. Character/vehicle presets should remain functional.
- Resize a sphere independently on all axes using Inspector and gizmo. Check its
  visual shape, collider overlay and contacts. Uniform spheres should stay spherical.
- Add two layers, assign a falling rigid body and floor, and disable their pair.
  Verify pass-through; enable again and verify contact. Check same-layer diagonal,
  triggers (including stationary ones), terrain colliders and save/reopen behavior.
- Select terrain and verify its controls are embedded in the Terrain component
  in an existing layout and after Reset Layout.
- Alt-Tab during Play: simulation/audio should pause and CPU/GPU usage should drop.
  Return after several seconds: no time jump or stuck keys. Test with the external
  Game window focused, then with both engine windows unfocused. Closing the engine
  must still honor the normal save/discard prompt.
- Bake a static terrain and mesh scene; check terrain occluders and chunk bounds in
  the selected-camera debug overlay. Sculpt/move the terrain: bake must bypass
  until rebaked. Terrain shadow casters should remain correct.

## Folder import, orbit capture and mesh-part selection

**Folder...** in Assets copies each selected folder into the currently open
Assets folder, preserving nested paths and empty directories. Dropping a folder
from the OS file manager uses the same background import queue. Existing folder
names get numbered copies rather than merging or overwriting. Supported model
sources inside the copied tree remain unchanged and load directly through format-specific decoders;
relative buffer/material/texture layouts remain in place. Import still rejects symlinks,
unsupported Blender sources and oversized batches (10,000 files, 1 GiB total,
256 MiB per file). Model decoding errors are reported when opening the source.

**Alt+left-drag** starts Scene orbit even after editing an Inspector/script text
field. It transfers focus to Scene, commits the active transform gesture, and
uses relative mouse deltas without relying on a Windows motion-event button
mask. Left-button release, Escape or window-focus loss releases capture. An
Alt-click without movement does not jump the view or change selection.

Scene selection now defaults to the visible **child/mesh part** hit by the ray.
The Scene toolbar's **Select model roots** checkbox restores assembly-root
selection; **Ctrl-click** still picks the part when that checkbox is enabled.
Visible triangles take priority over enclosing collider proxies, so a parent's
large collider cannot prevent selecting its mesh children. Children can then be
moved, rotated and edited independently in Inspector. Invisible/occluded children
and empty objects remain directly selectable through Hierarchy. This selects
existing child GameObjects/model parts, not individual vertices or arbitrary
triangle islands within a single mesh.

Manual verification (no automated tests):

- Import a folder containing two nested subfolders with identically named files,
  an empty directory, and a glTF with relative textures/bin files. Verify paths,
  original model placement, unchanged source files and decoded materials. Repeat import and check numbered
  copies, then select multiple folders and try OS folder drag/drop.
- Select a model, edit an Inspector text field, then Alt+left-drag in Scene.
  Confirm continuous orbit on Windows, including over a gizmo. Check plain
  Alt-click, Escape, release outside Scene and application focus loss; capture
  must clear and RMB/WASD must continue working.
- Instantiate a multi-part model, add a large root collider, and click separate
  visible parts: Inspector should show the exact mesh child. Toggle **Select model
  roots**, then compare plain click with Ctrl-click. Move a selected child,
  undo/redo, and verify the parent and siblings remain unchanged.

### Process and GPU usage

Debug > Profiler displays process resident RAM and CPU utilization normalized across
all logical cores (100% means all cores), sampled twice per second while open.
GPU memory usage is device-wide, not an attribution to LegacyEngine, and is shown
only when the OpenGL driver supports `GL_NVX_gpu_memory_info`. Unsupported drivers
show unavailable rather than an estimated number. Pause sampling freezes these values.

### When Bake level does not start

The Lighting window now reports missing prerequisites when **Bake level** is clicked,
rather than silently ignoring the click. A receiver must be an active, static mesh
or terrain without animation/dynamic rigid-body ownership. A source must be an
active, enabled light with positive intensity and **Mode: Static in the light
component**. Checking only the light GameObject's Static box is not sufficient.
Open/save a project first. At most 128 static light sources are supported.

Manually verify no-receiver, no-static-light, and valid-scene cases. In a valid
scene the progress display should appear; after completion verify assignments,
shadows, save/reopen persistence, and undo. This startup feedback change does not
establish that every reported bake-start failure has the same cause.

## Texture quality and packed model containers

Original OBJ/GLB/glTF/M3D/VOX files are not converted on disk. Expand the source model's
arrow in either Asset Browser layout to select virtual mesh/material/animation
members such as `Character.glb#Walk.leanim`. Source subassets are read-only; use
standalone overrides to edit materials/clips. Model Import scale writes only a
small `.import.json` sidecar, not converted geometry; Transform scale is independent.
Legacy packed engine containers still load and retain their editing behavior.
Decoded model data remains bounded to 256 MiB, with a 32 MiB encoded texture budget.
See [source models](models.md) for companion import/export and compatibility limits.

The multiple-object Inspector exposes fields on components shared by the whole
selection. Mixed fields are marked; editing a vector axis preserves other axes on
each object. Each field is validated for all selected objects before application.
Component runtime state and unrelated fields are not copied from the primary object.
Specialized script attachment, terrain brush and river point editors remain
single-object tools. Batch changes use the normal Undo/Redo and Play rollback.

In the Occlusion Culling window, the selected-camera visibility preview excludes
objects outside that camera's frustum and, when valid baked data exists, baked
occluded objects. It does not change authored Active flags. Preview overlays are
hidden so editor helpers do not obscure the retained visible geometry, except
for the selected camera frustum lines, which remain visible for orientation.

### Terrain tools and folder deletion

Selecting a Terrain exposes its editing controls directly in the Terrain
component. Expand the component for sculpting, painting, foliage and asset tools.

Folder deletion first attempts the normal Trash/bin operation with Undo support.
If that fails, the Assets browser offers a separate **Permanently delete** warning
with Cancel. Permanent deletion includes all folder contents and cannot be undone;
it is never attempted silently. Scene references remain missing until reassigned.

### Skybox loading and HDR storage

Skybox image decoding and ambient-color sampling run on the shared worker pool.
Unchanged cubemap descriptors are no longer parsed every frame; dependency stamps
are checked at most once a second per skybox renderer. Project/asset changes discard
stale jobs before they can upload. Crossfades wait for the requested textures to be
ready. Until an image loads, the ordinary tinted fallback remains visible.

HDR panoramas always use packed RGB9_E5 GPU storage (4 bytes/pixel rather than
RGB16F's 6). This reduces base-level texture storage by about one-third at the
cost of precision, especially for differently sized RGB channels. It is not BC6H
and does not modify the original `.hdr` file. There is no Compress checkbox or
runtime compression toggle; older serialized flags are consumed for compatibility.

The shader reconstructs sky rays at the fullscreen triangle vertices rather than
doing inverse-matrix transforms for every fragment. Performance gains depend on
scene, image size, hardware and resolution; they have not been benchmarked here.

### Prefab studio lighting and animation view modes

Isolated prefab editing uses a render-only warm key light, cool fill light and
minimum ambient illumination in the Scene view. These are not ECS entities and
cannot enter the hierarchy, undo history, prefab asset, linked level instances
or a bake. Exiting prefab mode restores normal Scene lighting. Game views and
asset-preview lighting are unchanged. The Animation window's Dope Sheet and
Curves buttons are aligned to the right of its track/frame status row.

## Standalone game export

**File > Export Game** opens native Windows/Linux packaging with metadata, start
scene and icon assignment. See [exporting a standalone game](exporting.md) for
layout, build requirements and encryption limitations.

Imported supported assets proactively warm their icon and hover-preview caches in
the default cache location, even before opening their browser folder. Inventory
and CPU work run in workers; GPU previews are serviced incrementally on focused
editor frames. Large imports may need several frames to finish warming.

### Decals and preview responsiveness

Use **Add Component > Decal** for box-projected image marks on opaque receivers;
see [Decals](decals.md) for placement, scripting and limitations. Game exports use
their independently chosen game icon.

Preview warm-up waits for idle input, spaces out generation and renders one hover
image for both cache resolutions. GPU readback uses pixel-pack buffers and fences
polled without waiting; cache serialization and writes run on workers with bounded
backpressure. These changes remove synchronous GPU readback/disk writes from the
normal preview save path. Very large prefab/model decoding and GPU uploads can
still have costs; desktop performance needs manual verification on target hardware.

### Header switch sizing and asset hover details

Component header Enabled switches use the current font/style measurements, stay
right-aligned inside the header, and are vertically centered. On narrow Inspector
panels the label hides (hover the checkbox for **Enabled**) and long component names
are clipped before the control. Clicking the switch does not also collapse the
component. Only components that already support enabled/active state get a switch.

Asset-browser hover details wait on the **current asset** for 1.5 seconds. Moving
to another asset, changing projects, or leaving/re-entering the browser resets
that delay. Shared detail-preview slots no longer return the previous asset's
image, waveform or text while a new asset is waiting for the preview-generation
budget; an empty/loading preview is preferable to unrelated information.

### Orthographic transform dragging

The level editor uses a gizmo-specific orthographic ray projection: it preserves
the rendered screen positions while placing the drag ray's near origin in front
of the active handle. This avoids reflected ray/plane intersections that could
send a transform to very large positive/negative coordinates. The orthographic
view, picking rays, scene Camera components and saved projection settings remain
unchanged. The gizmo's virtual camera anchor stays fixed for the duration of the
gesture. World/Local axes, snapping, hierarchy edits and undo retain their normal
behavior.

### Loading feedback inside Game

Play preloading shows only centered `Loading..` text over the Game view,
not a full-editor loading screen or progress bar. In a separate Game window and
in exported games, the text is centered in that window. Level transitions show
the same text in the rendered Game surface while staged assets load. Dependency
preloading remains enabled; scripts still start only after required assets are ready.
During blocking Play preload the surrounding editor remains a frozen snapshot,
not an independently interactive UI. It is captured from the completed back buffer
before swap rather than read from an unreliable composited front buffer.

### Saving added prefab children and keeping instance assignments

On a linked prefab instance (or one of its children), **Inspector > Save to Prefab**
writes the instance root and its full current child hierarchy to the linked
`.prefab` file and refreshes linked instances/saved levels. Use this explicitly
when you want instance-added children to become part of the reusable asset.
In Prefab Mode, **Save Prefab** also includes children added through model drops.
Prefab asset writes are file saves, not undoable scene-only edits.

## File and folder picker

**Editor Settings > File picker** selects **Zenity** (default on Linux) or the
built-in **ImGui** picker. This editor-wide preference is remembered across
restarts and applies to the startup launcher, Project Open/Save, asset file/folder
import, archive extraction destinations and export browse buttons. Changes apply
to new requests; an already-open dialog keeps its backend. On Windows the
Zenity/native option uses the platform's native picker instead.

Install `zenity` on Linux to use that backend. If it is missing or unsupported by
SDL, the request falls back to ImGui with an explanation; cancellation is not an
error and does not trigger fallback. The ImGui option needs no external dialog
program or portal. Native dialogs provide their own navigation and selection UI.
The following controls describe the ImGui option:

- Enter an absolute directory (or a path relative to the current directory) and
  press Enter. Use Up, Refresh, or double-click a folder to navigate. Windows
  drive buttons allow switching drives; Linux mount paths can be entered directly.
- Select a file, or enter a filename/path. Choose a file-type filter as needed.
  File/folder imports support Ctrl+click multi-selection. Folder pickers can
  select the current directory when nothing is selected.
- To make a folder, enter its name and click Create folder using name.
- Project Save adds `.legacy` if no extension is given, and asks before replacing
  an existing file. Cancel or close the picker to leave the request unchanged.
- Invalid paths and permission errors stay in the picker for correction.

### Responsive Inspector fields

Vector labels sit above equally sized X/Y/Z fields. Very narrow Inspectors stack
the axes vertically; the layout is recalculated from the current panel/font size
without saved table widths. Multi-object vector fields use the same layout.
Color labels also sit above a full-width control; at very narrow widths use its
swatch to open the full color picker instead of cramped numeric inputs. Existing
whole-value copy/paste/reset and undo behavior is preserved.

The Hierarchy's Create/Create child toolbar button is removed. Use the main
Create menu or Hierarchy right-click menus to create objects.

### Project launcher and load barrier

Normal startup opens a dedicated project launcher instead of an untitled editor.
Use **New Project** (plus icon), **Open Project** (folder icon), or a recent-project
card. New projects need a new file in their own project folder; existing Assets
and Settings are protected from accidental reuse. Both picker modes support
folder creation and cancellation without leaving the launcher.

The editor is revealed only after its saved current scene and referenced assets
have been prepared and first-use rendering has warmed privately. Project opening
keeps the launcher or previous editor image visible; it does not present a black
loading screen or a partially loaded editor. A failed startup open stays in the launcher; a failed later
open keeps the previous editor world. Newly assigned scene assets also complete
their first-use loading before drawing; very large assignments can pause a frame.
Manual verification steps are recorded in `docs/manual/asset-streaming-and-cpu.md`
in the source repository.

### Window dragging and pacing

Floating editor windows can only be moved by dragging their title bars, not empty
content areas. Docking and controls inside windows remain interactive.

The editor's non-Play loop and level view run at up to 60 FPS. The Game follows
project VSync (on by default for new settings) and runtime pacing. Scene rendering
stays capped at 60 Hz during Play. The embedded Game shares the editor's frame
loop, so ImGui input/layout processing follows Game cadence while playing; this
is not a separate threaded 60 Hz UI loop. The former editor FPS-limit slider is
removed; old preference files still load.


## Code editor preference

**Settings → Editor Settings → Code editor** selects **Script Editor** (default),
**Code** (VS Code) or **Zed**. The choice is an editor-wide preference, saved independently
of projects and included in settings undo/redo. Existing settings without the new
preference select Script Editor. The former unused external-editor slot is
retained only for file compatibility; Sublime is not an offered choice.

Double-click a `.luau`, `.lua`, or `.ls` asset or use **Edit script** in its context menu. Code/Zed
launch with a separate filename argument, not shell-interpolated commands. Their
CLI must be installed/on PATH; Windows Code also checks standard installation
locations for Code.exe. Launch failures are reported by Assets. The integrated
panel can be reopened from **Windows → Script Editor** or Settings.

### Integrated authoring

- Up to 16 script tabs with full path, dirty marker, syntax highlighting, line
  numbers, code folding, automatic indentation and paired brackets.
- Embedded **Roboto Mono** at 17 px; no dependency on installed system fonts.
- Undo/redo, selection, clipboard, find/replace, multi-cursor editing and bracket
  matching supplied by the native text editor widget. **Ctrl+S** saves; **Ctrl+F**
  opens find; **Ctrl+Space** requests completion.
- Automatic API completion for `self`, catalogued component and namespace
  members and language keywords. Labels show signatures. This is lightweight
  declaration inference, not a full semantic language server; arbitrary expressions
  and scope-perfect type inference are not promised.
- Unsaved buffers compile after a short debounce using the native Luau compiler
  on a bounded background job. This checks syntax, not semantic API/type correctness.
  Source is **never executed** by checking. Stale results
  are ignored. Errors/warnings appear in line markers and a clickable diagnostics
  list; **Check** requests another compilation.
- **Save** enforces the runtime's 64 KiB source limit, detects external file changes
  rather than overwriting them, and writes via sibling temporary/backup files. A
  leftover `.editor-backup` is a recovery copy: inspect it before removing it. Tabs
  and application exit prompt Save/Discard/Cancel for unsaved buffers. Hiding the
  panel keeps its buffers. Tabs remain bound to their original full paths across
  project changes; switching projects never silently overwrites a different asset.

Authoring buffers are not scene/component properties and do not roll back on Stop.
Saving does not hot-reload running modules: Stop and Play to load source changes.
Runtime errors still go to the diagnostics Console; editor markers are compile
errors, not a debugger. No runtime eval, gameplay UI or script pre-quit hook is added.


### Offscreen hierarchy rows

The hierarchy flattens expanded/search-matching branches and clips fixed-height
rows to the scrolling viewport. Offscreen objects are not deleted or hidden in the
scene; their row widgets/icons/text simply are not submitted. A parent-to-children
index avoids repeatedly scanning the entire scene for each displayed row.
Shift selection uses the full logical expanded row order, including offscreen
rows. Open context-menu and active drag-source rows remain submitted while needed.
Search still includes ancestors and temporarily expands matching paths; collapsed
branches remain excluded outside search. Tree expansion changes appear on the next
frame. ECS enumeration, filtering and flat-list construction still run each frame;
this is UI submission culling, not a claim of constant-time scene traversal.

### Integrated script browser and gameplay mouse capture

The Script Editor includes a Scripts sidebar containing only `.luau`, `.lua`
and `.ls` files beneath the active project's Assets root. It preserves the folder
hierarchy and omits folders without scripts. Click a filename to open/select its
tab; hover for its project-relative path. Refresh rescans immediately; visible
browsers also refresh periodically. Existing tab limits and unsaved-change prompts
still apply. The general Asset Browser remains unchanged.

While gameplay/API mouse lock is active, input is routed to the game rather than
the authoring interface. Mouse interaction, editor keyboard shortcuts, docking,
window/tab resizing, Inspector edits and file selection are blocked. Escape
releases capture; click back into Game to allow gameplay capture again. Focus loss
and stopping Play retain their normal release behavior. Scene RMB navigation
continues to use its separate capture path.

## Script Editor, component state and project organization

Script Editor defaults to the bottom dock beside Console and Assets. Its folder
pane has script/folder icons and a draggable right edge; drag the source pane's
bottom edge to resize the diagnostics list below. Completion popups are bounded
by the source area and dismissed on scrolling. The workspace layout revision
changes once to place the renamed panel in its new default dock.

Component headers no longer contain an enabled checkbox. Right-click a header
and select **Disable** or **Enable**; camera activation uses the same menu while
preserving the single-active-camera rule. Script has the same context action.
The GameObject active checkbox and Static control remain in the object header.

Project now offers **Rendering Settings** and **Tags**; the Levels submenu was
removed (level assets and runtime level APIs remain). Backface culling is always
on. In the Layers window right-click a named layer and choose Delete, then confirm
or cancel in the modal. No per-row Remove buttons are shown. Deletion reassigns
active-scene objects to Default and clears that bit in their raycast masks.

### Tags

Add tag names in **Project → Tags**, Enter to rename an existing entry, or right-click
to delete it. `Untagged` is built in. Select a tag in the Inspector above Layer.
The registry is stored in `Settings/Tags.json`; assignments are stored by name in
project/level/prefab objects and copied with objects. Runtime changes roll back
with Play. At most 128 custom names, each up to 64 bytes, are supported. Registry
editing is disabled during Play; scripts assign existing names, not new registry
entries. Renaming/deleting updates assignments in the active scene only; other
saved levels/prefabs are not implicitly rewritten. Their old assignments remain
stored and visible until explicitly reassigned/saved.

```lua
self:setTag("Player") -- define Player in Project > Tags first
print(self:getTag())
if self:compareTag("Player") then print("Player object") end
self.tag = "Untagged"
```

### Prefab script fields

Use an ordinary string global such as `prefabToSpawn = Prefab("")` (the Prefab API
returns a path string). Its field appears automatically; drop a `.prefab`
asset onto it. A selected `.prefab` path also offers a filtered asset picker.
Call `spawn(prefabToSpawn, Vector3(0,0,0), Vector3(0,0,0))` from a callback; a prefab
asset drop assigns a path, not a live GameObject reference. No custom language
syntax or annotations are involved. See `data/examples/luau/PrefabField.luau`.

### GameObject/component reference assignment

Script reference overrides now use a drop-zone button rather than a dropdown.
Drag a GameObject from Hierarchy onto the field, or drag a matching component's
Inspector header. GameObject fields also accept a component header to assign its
owner. Typed component fields reject mismatched component headers and objects
without the required component; component-header drag IDs are mapped independently
from scripting type IDs.

Click the field to browse a searchable hierarchy popup. GameObject fields show
all objects. Component fields show matching owners and only the ancestor branches
needed to locate them. Nonmatching ancestors are dim navigation context, not
assignable choices. Expand with the arrow, click a matching name to assign, or
choose **None** to clear. Duplicate names remain distinguishable by their parents.

The same controls are used for Bone Attachment animated-model sources and TPS
follow targets, including multi-selection; their existing source/model and cycle
restrictions still apply. Bone/node names and asset selections are not GameObject
references and retain their own pickers. Changes use the usual scene undo/save and
Play rollback paths; the popup never changes the main Hierarchy selection.

### Discord Rich Presence project option

**Project → Discord RPC → Enable Discord Rich Presence** is off by default. Enable
it before Play to permit scripts to publish activity through the local Discord
desktop client. It saves to project settings, participates in Undo/Redo, and is
included in exports. See [Time and Discord RPC](time-and-discord.md) for fields,
refresh/status semantics and platform verification limits.

Script Editor's errors area starts one line tall. Drag the horizontal divider
above it upward to expand the list, or double-click the divider to collapse it.
The source uses the remaining height; expansion is retained per open script tab.

Optional typed script slots use standard Luau globals such as
`bigNoAnim = nil :: AnimationClip?` or `body = nil :: RigidBody?`. Asset fields are
filtered by declared type, including when empty; component fields retain matching
hierarchy selection. Source metadata loads automatically and refreshes after
same-file edits using throttled metadata polling. Same-typed instance values
remain intact; changed field types reset incompatible saved values. See [empty typed slots](scripting.md#empty-typed-inspector-slots).

### Native desktop controls and dialogs

The editor explicitly requests window borders. On Linux it prefers X11/XWayland
before Wayland so desktops without SDL/libdecor support still provide native
minimize/maximize/close controls. An explicit SDL_VIDEO_DRIVER environment choice
is respected; pure Wayland sessions still need compositor decorations or libdecor.

File/folder selection now exclusively uses SDL's default platform dialog backend.
There is no ImGui file browser, forced Zenity driver or backend setting. Native
errors are returned to the calling tool rather than opening a custom fallback.
Old saved file-picker settings are ignored while retaining their format slot.

Animator transitions use direct straight arrows with arrowheads at their target.
Opposite directions have offset lanes; self-transitions use a small loop. Arrows
remain clickable to edit conditions/fades; Entry and Any State are preserved.

### Memory usage

Debug > Profiler > Memory breakdown shows sampled estimates for scene component
pools, undo/redo pools and signatures, decoded audio PCM/voices, collider vertices,
model JSON DOMs, mesh GPU buffers, material textures and shadow atlas storage.
CPU/GPU categories are separate: these are partial allocation estimates, not a
complete decomposition of resident process RAM. Nested component payloads, shared
terrain, animation/script runtimes, audio device buffers, physics bodies, render
targets, previews, fonts, driver caches and allocator overhead are not fully
attributed. DOM sizes are approximate; counts include renderer-resident caches.
Memory traversal occurs at most once a second while the expanded panel is visible.

Physics now retains 1 MiB of scratch rather than 32 MiB, with safe temporary heap
fallback for complex steps. This reduces reserved scratch by 31 MiB; it does not
promise a 31 MiB RSS drop because untouched pages/allocators/driver residency vary.
Undo/redo retain at most 64 entries and prune older entries above 32 MiB of tracked
pool/signature storage per stack. The latest entry is always kept, even if oversized.
The baseline and untracked component-owned payloads are additional; this is not a
hard total-process memory cap. Large scenes may therefore have fewer undo steps.

### Editor theme presets

The previous Legacy Dark, Grey, Classic Light, Classic Dark and Atomic themes
have been removed. Old numeric preferences fall back to Midnight Blue; newly saved
preferences retain the selected replacement theme. Switching resets all style
metrics and colors without rebuilding fonts or changing project assets.

ImThemes credits: Purple Comfy by RegularLunar; Rounded Visual Studio by
RedNicStone; Classic Steam by metasprite; Comfortable Dark Cyan by SouthCraftX;
Dark Red (original title “DUCK RED nope! is DARK RED”) by for40255. Exported legacy
TabActive/TabUnfocused/NavHighlight names map to current ImGui equivalents; the
old close-button width maps to TabCloseButtonMinWidthUnselected. Newer tab
overlines use the corresponding selected-tab color.

### Optional GPU texture compression

**Project > Rendering Settings > GPU texture compression (BC3)** opts into lossy
GPU block compression for supported color textures. It defaults off. Unsupported
GPUs retain RGBA8; normal maps, baked lightmaps and full-resolution previews remain
uncompressed. Source images stay unchanged. Changing this setting invalidates the
material texture cache; initial uploads can take longer. This reduces resident
GPU storage where supported, not source decoding RAM or archive size.

### Transform Undo memory

Transform-only edits retain changed Transform values rather than another full
World snapshot per history entry. Multi-object values and selection are retained.
Structural edits, component edits and parent bookkeeping changes use the existing
snapshot fallback. One complete baseline remains in memory, and committing or
restoring can still temporarily copy the World. The history limit remains 64
entries with the existing per-stack memory ceiling.

### Shared resource cache budgets

**Project > Rendering Settings > Cache budgets CPU/GPU (MiB)** configures shared
resident-cache admission limits, default **512 MiB CPU / 512 MiB GPU**. Each value
must be 64–8192 MiB; press Enter to apply. The setting is disabled during Play,
supports Undo/Redo and is saved in Rendering.json for exported players. Older
settings versions default to 512/512. Lower limits apply at subsequent admissions;
changing them does not synchronously evict a scene while the setting is edited.
The Profiler shows combined managed usage against both limits.

Models, all MaterialTextureCache instances (including terrain/foliage), AudioSystem
and AnimationSystem participate in the same main-thread pressure coordinator.
Clients with the least recent activity are asked to reclaim unused resources.
Textures evict old-frame entries; audio evicts clips without active/paused voices;
animation evicts cached clips not referenced by loaded states; model eviction
retires unreferenced model groups, skin streams and typed metadata. Current World
model references, source/part dependencies and preload model/texture working sets
are protected. Over-budget active sets cause descriptive load errors, not silent
eviction of resources in use. Existing local texture/audio/count safety caps also
remain in effect.

These are managed-cache budgets, **not hard process RAM or total driver VRAM
limits**. Pending worker decode results, transient parsing/mixing/pose allocations,
miniaudio internal decoder memory, physics, Undo, UI, framebuffers/shadows and
unrelated subsystem allocations are not globally reserved. Reporting is estimated
and may lag dynamic active-state growth until the next update. Compression uploads
use conservative admission estimates. Actual RSS/VRAM still needs profiling.

### Distance-based animation pose throttling

Enable **Project > Rendering Settings > Distance-based animation pose throttling**
to reduce distant skeletal pose/skinning work. Default is off, including for older
projects. It is saved for exported players, supports Undo/Redo and cannot be changed
from this panel during Play. Rates are full rendering rate below 30 world units,
approximately 30 Hz from 30–80, and 15 Hz beyond 80. Distance is measured to the
current conservative scaled mesh sphere rather than only its origin.

Only visual skeletal poses are held between samples; there is no interpolation.
Animation clocks, transitions, gameplay/property tracks and events still run at the
normal update rate. Active crossfades and their completion, animation commands,
clip/event-instance changes and clock rewinds force a refresh. Enabled Bone
Attachment source ancestry, Scene/editor views and prefab previews bypass the
throttle. Returning to a closer view/rate forces an immediate refresh. Shared
Scene/Game views can therefore eliminate the saving while Scene is also rendering
full-rate. Shadow passes reuse the same held visual mesh, not a different pose.
Profiler shows updated/reused visual pose counts for the last rendered view.

This is distance-based throttling, not offscreen culling: near offscreen objects
remain full-rate. Held distant poses can look less smooth. Desktop checks of
multiple cameras, attachments, crossfades and shadows are still needed; no measured
FPS improvement is claimed from the display-free scheduling checks alone.

### Mesh visibility hierarchy

Ordinary mesh draw collection now queries a CPU bounding-volume hierarchy (BVH)
before material resolution. It rejects whole out-of-frustum groups, then applies
the original sphere test to surviving leaves. The hierarchy refits moving/animated
bounds every view, rebuilds on membership changes, and periodically rebuilds after
movement to keep partitions useful. Scaled conservative sphere bounds preserve
rotation, mirrors and non-uniform scale handling. Draw iteration/transparent sort
order is unchanged. Profiler last-view BVH counters show leaf sphere checks and
rejected groups.

This is mesh visibility broad-phase acceleration, not a whole-scene streaming or
GPU-driven rendering rewrite. Gathering/refitting bounds and draw-packet traversal
still scan mesh entities. Terrain/particles/effect-specific culling, shadow passes,
occlusion and the selected-camera visibility-preview path keep their existing
logic. It does not skip gameplay, animation clocks or physics. Desktop inspection
and large-scene profiling are pending; fewer plane tests alone do not prove a
net FPS improvement for every scene.

### Component and structural Undo deltas

Beyond Transform-only values, history can now retain sparse **changed-entity**
component bundles for property edits, component add/remove and structural edits.
All registered components on changed entity slots are copied as values, with
allocator metadata so restoring deleted/reused slots preserves IDs/generations.
Entity identities are part of history signatures. Dense edits fall back to full
snapshots when the sparse representation would be larger. One complete baseline
and temporary World staging remain; this is not a zero-copy Undo system.

These are entity-granularity deltas, not per-field commands. Sparse-set index arrays
and entity allocator metadata still consume space; shared payload behavior follows
existing World snapshot semantics. Selection and filesystem callbacks retain their
prior Undo/Redo ordering. Desktop terrain/prefab/hierarchy/Play rollback workflows
still require interactive verification.

### Resident memory attribution and diagnostic logs

Open **Profiler > Resident RAM details (OS pages)** and click **Capture resident
pages**. Linux reads `/proc/self/smaps`, groups all mappings by pathname/anonymous
label, and displays RSS, private/shared resident pages, proportional RSS (PSS), and
swap. The rows reconcile to that capture's total. Virtual mapping sizes are in
hover details and exports; they are not physical RAM. Windows scans committed
regions with VirtualQuery/QueryWorkingSetEx and groups resident pages as images,
mapped files, or private allocations; PSS is unavailable there. Windows runtime
validation remains pending. Captures are non-atomic and allocate report buffers,
so they can differ from the process RSS counter sampled at another instant.

Use the filter to locate libraries/mappings; zero-resident mappings remain listed.
**Save resident report + log snapshot** writes `resident-memory.txt` in the displayed
log directory, including separate managed-cache allocation estimates. The previous
report is overwritten. Optional five-second capturing runs only while this panel
is expanded and sampling is not paused; capture manually if scan overhead matters.

An OS mapping is not an engine subsystem. Anonymous heap pages contain allocations
from multiple systems plus allocator-retained free pages. GPU/system driver pages,
shared pages and special mappings follow OS accounting semantics. There is no
honest way to distribute every byte of a 500 MiB process among engine subsystems
from the existing counters. Engine allocation/capacity estimates remain separate,
are partial, and **must not be added to RSS or subtracted to claim an exact unknown
remainder**. Full allocation call-stack attribution requires an external profiler
or a future tagged allocator covering third-party libraries as well.

**Profiler > Detailed diagnostic logging** displays the persistent log directory
and lifecycle event toggle. Editor and exported player SDL logs go to `engine.log`;
resource events include model queue/ready/failure, texture dimensions/GPU bytes,
audio decoding/streaming, budget reclamation/rejection, Undo commits/restores and
requested memory snapshots. Entries carry epoch-millisecond timestamps, thread
IDs and categories. Existing errors remain logged even if lifecycle detail is off.
Set `LEGACYENGINE_VERBOSE_LOG=1` before launching for SDL debug verbosity.

Logs rotate at 8 MiB each, with three backups (about 32 MiB total per log directory).
No unbounded in-memory history or per-frame logging queue is added. Crash signal
handlers still use their minimal raw stderr path, not allocating/locking file I/O.
This is diagnostic lifecycle coverage, **not literally every allocation, script
instruction, property edit or GPU call**. Multiple simultaneous engine processes
sharing the same preference directory do not have cross-process log locking.
Paths and script log messages can contain private data: review reports/logs before
sharing. Disk errors are visible in the panel; do not assume logging is available
on read-only/full storage.

### Named project creation

New Project's selected filename supplies the project name and its parent supplies
the destination directory. Selecting `Games/My Game.legacy` now creates
`Games/My Game/My Game.legacy`, with Assets and Settings inside that folder.
Invalid cross-platform filename characters/control bytes are removed; trailing
spaces/dots are stripped, empty names default to New Project, Windows reserved
names are prefixed, and long names are shortened without splitting UTF-8 sequences.
An existing project directory is never overwritten. If the initial save fails,
only the new directory created by this operation is removed. Error messages remain
visible in the launcher. Open Project and Save As retain their existing paths.

### CDLOD terrain

The visible terrain pass now defaults to instanced, heightmap-sampled CDLOD. See
[CDLOD design and manual verification](../docs/manual/cdlod.md) for the full implementation,
LOD/morph math, compatibility limitations and pending GPU validation. The new pass
uses height-based Lambert color; legacy texture layers remain stored and can be
viewed with the Profiler's CDLOD comparison toggle. Existing terrain shadow and
collision generation are retained, not replaced by the CDLOD visible mesh.

### Custom TOML themes

Create a `Themes` directory inside your project, or inside the editor's current
working directory. Add files such as `Themes/dark.toml`. Open **Editor Settings**
and choose its `themeName` in **Theme** (filename fallback when omitted). **Refresh themes** rescans files and reloads
the selected theme; reopening settings also rescans. Hover a custom entry to see its full file path; duplicate names have separate UI identities. Selection persists by absolute
file path, not list index. Missing/invalid selected files fall back to Midnight Blue;
errors appear in settings without rewriting the file or removing its preference.

Start with [the example](examples/custom-theme.toml). The supported ImThemes TOML
subset is root camelCase style assignments (the same metrics used by the bundled
presets), followed by `[colors]` with quoted `rgba(R, G, B, A)` values. RGB uses
0–255, alpha uses 0–1. Vectors use two-number arrays. Direction values are quoted
`"Left"`, `"Right"` or `"None"` (None only for the window menu button). Comments
begin with `#`. Legacy `TabActive`, `TabUnfocused`, `TabUnfocusedActive`,
`NavHighlight` and `tabMinWidthForCloseButton` are accepted. Omitted fields inherit
Dear ImGui Dark defaults, not the previously selected theme. No fonts are loaded.

This is not a general TOML document loader: nested style tables, arbitrary
metadata other than `themeName`, multiline arrays/strings, hexadecimal colors and alternate color array
formats are not supported. Unknown fields, duplicate keys, malformed/nonfinite
numbers and out-of-range colors are rejected with a line number. Files are limited
to 256 KiB. Themes are local editor preferences, not gameplay rendering settings.

Manual visual verification: copy the example, select it, change a color and refresh;
restart to check persistence; try an invalid color to check error/fallback behavior.
C++ syntax checks passed; desktop dropdown/restart verification remains pending.

### Animated loading indicator

The startup/player and editor Play preload overlay uses ImSpinner's
`SpinnerFadeBars`: three white fading bars centered in the loading area. Editor
Play keeps the captured editor backdrop and limits the black loading area to the
Game view. Animation uses elapsed wall time; it is not tied to the number of
preload iterations. Existing project-open operations that suppress the overlay
continue to retain the launcher/editor rather than flashing a loading frame.
Asset preparation and GPU upload scheduling are unchanged, so a long synchronous
upload can still pause the animation. Desktop visual verification remains pending.

### Low-memory core

The Profiler includes **Low-memory core (adopted allocations only)** for the new
fixed-capacity arena/pool/cache APIs, configured by optional
`config/memory-budget.ini`. Its accounting is separate from legacy caches and
process RSS. See [ownership, complete source files and RAM measurement checklist](../docs/manual/low-memory.md).
Live Entity handles are now 32-bit and material texture GPU ownership uses the new
cache. Particle simulation uses fixed-capacity tracked SoA buffers; ECS component
values now use reusable tracked pages with 16-bit sparse indices. Most resource
loaders and automatic bounded gameplay reservation still need migration;
a 100–200 MiB whole-process footprint has not been established. A World supports
65,535 entity slots (including retired slots); saved JSON/project formats remain
unchanged, but all engine modules must be rebuilt for the compact Entity ABI.

Particle buffers are prepared on component attachment and explicit settings edits,
not grown by simulation. The Particles budget includes reserved capacity and Undo/
Play snapshot copies, so reduce emitter maxParticles or adjust the optional config
if an allocation is rejected. Direct C++ settings edits require prepareStorage();
normal Inspector/Lua settings paths do this automatically. Particle rendering is
warmed during preload and uses fixed-capacity tracked CPU staging after init.

ECS pages and entity metadata appear under the Entities budget (default 24 MiB,
including staged/Undo Worlds). Engine C++ APIs reserveEntities/reserveComponents
and sealStorage support bounded mutation; normal editor/player Worlds remain
unsealed so existing dynamic spawning is not silently disabled. The aggregate
tracked ceiling remains 96 MiB even when subsystem ceilings sum above that value.

The main renderer now owns mesh VBO/EBO/VAO objects and lit/unlit linked programs
through a fixed-capacity reference-counted GL cache. Mesh metadata allocations
appear under Meshes; shared ownership metadata appears under Core. These are not
whole-process RAM or exact driver VRAM counters. Public mesh handles now include
generation checks and reuse retired slots safely; they are still borrowed, not
per-consumer strong asset references. Material cache nodes are tracked with LRU
replacement; nested strings and other shader/effect objects still need migration. Real GPU rendering validation remains pending.

Main-renderer async mesh/texture upload allowances now reset once per application
frame, shared across Scene/Game view draws. New runtime assets can remain pending
while loading; mesh GL deletions drain in bounded batches. This does not yet bound
all terrain/effect uploads or CPU/driver work. Mutation-safe ECS iteration reuses
Frame-tagged per-thread scratch after warming; C++ callers can explicitly reserve
and seal it. Level publication reserves decoded pool headroom, but leaves dynamic
types unsealed for compatibility.

New exports use authenticated LZ4 chunks, defaulting new export settings to 1 MiB.
Existing export chunk choices and old raw/Zstandard packages remain supported.
The player maps encrypted input and releases exhausted decode chunks before the
next; assets still materialize to private runtime files. Full process-memory and
real-GPU validation remain pending.

Shared cache-pressure reclamation is now capped at eight logical callbacks per
application/loading frame across model, material-texture, audio and animation
caches, including own-cache recovery. The low-memory profiler shows used/remaining
callbacks. Models/textures/asynchronous animation clips retain decoded queue
results when deferred; audio voices retry instead of stopping on backpressure. This cap
is not a byte/time limit and does not cover every explicit unload/effect cache.

Resolved mesh components now carry runtime-only GL ownership leases. Copying a
bound component into duplication/Undo retains its mesh objects; ordinary pressure
eviction skips those leased mesh entries. Late snapshot destruction after renderer
shutdown is safe through an invalidated lifetime domain. Raw MeshHandle is still
a borrow: custom C++ callers can use retainMesh/assignMesh for immediate binding,
while direct component assignments bind on the next renderer draw. Materials,
CPU model records, other shader/effect objects and level-root lifetimes are not
fully covered. See docs/manual/low-memory.md for the staged ownership limitations.

Resolved mesh components additionally retain immutable CPU material/model records,
main lit/unlit programs, and resident diffuse/normal/lightmap texture variants.
Undo copies retain these ownership fields; normal cache pressure skips retained
resources. Material hot reload publishes a new version instead of mutating old
snapshot data. Explicit GPU cache teardown invalidates lifetime domains so late
snapshot cleanup stays safe. Raw edits before resolution, auxiliary effect caches,
and immediate whole-engine last-consumer unloading remain outside this pass.

Auxiliary texture consumers now retain runtime owners too: particles, decals,
light shafts, terrain layers/lightmaps/materials, foliage and spotlight cookies.
Foliage prototypes retain shared geometry bundles and skybox components retain
cache-owned textures/programs/VAOs. Runtime lease copy/release is synchronized for
independent worker captures and late cleanup; actual GL work stays on the render
thread. Concurrent access to the same mutable component/World is still unsupported.
Borrowed raw handles require explicit owner retention; cached warm resources still
use pressure eviction rather than unconditional last-component-release unloading.

The chosen [asset ownership policy](asset-ownership.md) uses bounded warm caching.
Public asset edits reconcile on the next renderer synchronization, including
inactive/culled selections; custom C++ code can use assignMesh/assignModel/
assignMaterial for explicit assignment boundaries. Immediate unloading on every
last-component release is intentionally not the selected cache policy.

The low-memory panel now includes shared streaming operation/byte/time counters,
allowances, deferrals and atomic-oversized work. See
[streaming admission](streaming-budget.md) for its cooperative (not hard realtime)
limits. First-use assets can remain pending instead of blocking the editor while
a worker decodes; runtime fallbacks remain until publication is admitted.

World component pages now use [level-root arenas](level-roots.md). Play saves an
independent checkpoint root and Stop transfers it back without making a third
ECS copy. The low-memory panel exposes the live root's usage and loaded sample.
Nested payloads retain their existing owners; these numbers are not whole-scene
RAM. A failed full World restore now leaves the target intact.

Additional level-memory accounting now includes terrain's shared payload arrays,
script-field map nodes and VM allocator blocks (Scripts tag). ECS entity/index
metadata is root-backed too. Terrain snapshots preserve shared data through level
unload; their memory is released only after the last owner goes away. General
component strings and third-party physics allocations are not yet fully tracked.

Physics diagnostics now include custom-allocator-enabled Jolt heap/scratch/fallback
blocks and tracked native body/contact nodes. The default Physics tag ceiling is
32 MiB within the aggregate tracked limit. This is not proof of graceful recovery
from physics budget exhaustion; see [level memory coverage](level-roots.md).

Normal device mixing now reuses bounded envelope slots and retained sample/mix
scratch. Explicit render-by-value and oversized offline render calls remain
allocation-capable. Cache accounting includes retained mixer backing. Full Linux
configuration is still blocked by the dependency SDK download; Windows/GPU runs
are not established by the manual null-device checks.

The low-memory budget table now includes shared image Staging reservations
(default 64 MiB, subject to the aggregate limit). Texture/skybox jobs can defer
under pressure or report a terminal size error when a single image job cannot
fit. Known image buffers are covered; internal decoder workspace and non-image
staging remain outside this ceiling. See [streaming admission](streaming-budget.md).

Asynchronous runtime audio clip output now shares the Staging budget with image
jobs and retains its reservation until resident-cache publication. Explicit and
level-preload vector decode paths are not yet migrated; internal decoder workspace
is not included. Long audio keeps the existing streamed-window path.

Level audio preparation now carries PCM staging reservations through transition
publication. Temporary preparation pressure retries with a 25 ms backoff and the
original loading deadline; it does not immediately discard the active scene.
An own-job PCM set that cannot fit reports a size error. Full transition runtime
and mixed PCM/image working-set progress still need validation.

Animation resident-memory reporting now avoids its former per-report temporary
set allocation. Runtime clip publication participates in shared streaming
admission; explicit preloaded clip-bank handoff remains bulk. Pose, command and
decoder staging allocations are separate unfinished work.

Compressed JSON/CBOR input and expanded byte buffers now share the Staging budget.
Oversized input is rejected before buffer allocation; model/animation worker
pressure can retry rather than repeatedly reading an invalid future. Parsed DOMs
and internal parser/codec workspace are not included. Built-in seekable asset
streams are supported; non-seekable compressed streams are explicitly rejected.

The Meshes budget now includes persistent model/skeleton and animation track/key
arrays, including copied animation-editor key data and shared skeleton allocation
blocks. Immutable skeleton owners can survive level unload; weak caches retain
counted shared blocks until released. Strings and evaluated poses are not covered
by this array migration. The default Meshes ceiling remains 16 MiB.

Meshes accounting now also includes CPU mesh vertices, indexing/hash scratch and
prepared skin upload streams. Large source/index/skin overlaps may require raising
the configured Meshes ceiling (default 16 MiB); there is no untracked fallback.
This accounts CPU backing, not GPU driver storage, and does not establish complete
native pressure recovery or no-allocation rendering.

Skeleton evaluation has reusable caller-owned TRS/mask/output workspace APIs.
GPU skinning reuses its evaluation and palette scratch, with retained capacities
reported and cleared on teardown. Per-draw pose-map/results and several other
rendering temporaries still allocate; no-allocation rendering is not established.

JSON DOM object/array/value and binary backing now uses a configurable Documents
budget (32 MiB default), subject to the shared total. Live documents/copies can now
reject on that ceiling. std::string character buffers remain outside it. Compressed
asset zlib/Zstandard contexts use tracked Staging callbacks; workspace failure is
not guaranteed to be retried automatically. SIMD parser and source-importer
workspace are still not fully covered.

Native script console text and container backing, scene-query/entry arrays,
task-list nodes and event queue/registry arrays now share the Scripts budget with
Lua blocks. Event name/value and task callback strings still need coverage.
Transcript allocation failure drops the line; event queue admission failure
returns false. Full live native-binding pressure behavior remains unverified.

Retained queued-event string arguments/names, listener names and task callback
names now use tracked Scripts character backing. Public producer temporaries
remain separate. The SIMD JSON parser now reserves a conservative workspace
envelope under Staging, with explicit capacity/depth. At the default ceiling,
roughly 4 MiB JSON input can exceed workspace admission even though the file-format
limit is larger; call-site retry and importer/string coverage remain incomplete.

Asset CBOR/compression output and terrain/collider/LOD-authoring CPU arrays now use
tracked backing. These share Documents/Meshes limits with retained data, so authoring
operations may reject large overlap sooner. Serializer/native importer workspace
and operation-level pressure recovery are still incomplete.

Ordinary JSON file reads now measure and bound input before allocating a tracked
Staging byte buffer. Input and SIMD workspace overlap is checked together; a known
impossible working set rejects before read allocation. Changed/truncated reads
reject. This helper requires seekable input and does not account retained JSON
character buffers or all native I/O overhead.

Engine-owned source-import lookup/generated-document tables and image/weight
buffers now use Documents backing. Texture reads enforce packed-image limits
before allocation, including embedded stream output. A real OBJ/material/texture
manual previously passed tracked cleanup and Documents exhaustion with the former
importer. That result does not validate the replacement format loaders. Native
parser internals and metadata character buffers are not completely accounted.

### Missing scene assets on open

Opening a project prunes missing scene asset references before preload rather
than rejecting the entire project. Entities and hierarchy remain intact, but
components backed by absent models, terrain, scripts, audio, animation,
controllers or prefab files are detached. Missing material/lightmap/texture and
skybox assignments are cleared. Mesh colliders following a missing rendered
model are detached as well. Missing registered level files are omitted from the
loaded level list; another available level can be selected normally.

This repairs the in-memory scene and registry; it does not delete files or
silently overwrite the project on disk. Saving persists the repaired scene.
Invalid project data, unsafe paths, unreadable/corrupt existing files and package
authentication failures remain errors. This is not a recursive repair of the
contents of existing material/controller/prefab assets.

### Edited property recovery

Project/level JSON loading now retries invalid property data through a load-only
repair pass. Mistyped or nonfinite/out-of-range wire-format scalar values become
zero, false or empty strings; malformed vectors become zero vectors. Each
component is then checked with the existing decoder. A component whose values
still violate its invariants (for example zero dimensions or an invalid enum)
is nulled by removing that component, preserving its object and hierarchy.
An invalid editor camera resets to the safe default camera, since a zero camera
cannot produce a usable view. Valid scenes bypass the repair pass.

This does not repair broken JSON syntax, unsupported file versions, invalid
hierarchy/document structure or unsafe project asset roots. Legacy positional
text projects remain strictly validated. Save/export validation stays strict;
repair does not silently overwrite the source file.

### Textured terrain rendering

Terrains with authored diffuse/normal textures or layer materials use the
existing layered/splat terrain renderer, including when CDLOD is enabled.
The current CDLOD shader only supports height-color shading, so using it for
textured terrain hid the assigned textures. Untextured scenes can still use
CDLOD. Until CDLOD gains texture-layer support, a view with any active textured
terrain uses the layered path for all terrains in that view.

### Play and window focus

Active editor Play sessions continue updating scripts, animations and fixed-step
physics when both editor/game windows lose keyboard focus. Previously the editor
blocked on focus restoration, making the entire running world appear frozen.
Gameplay input remains focus-gated and mouse capture is released on focus loss.
Background Play yields briefly each frame to avoid an uncapped compositor loop.
Idle Edit mode and explicitly paused Play retain focus-based suspension. Native
physics faults still deliberately pause Play and now display their reason; they
must not be bypassed by continuing an invalid simulation.

### Terrain cache stability and missing-file follow-up

The layered terrain cache no longer evicts recently used Scene/Game-view tiles
just to admit another visible tile. At its 1024-entry limit it uses one reusable
immediate-draw overflow buffer, keeping resident geometry stable rather than
cycling eviction and deferred reuploads. Overflow adds synchronous mesh/upload
work and is a correctness fallback, not a zero-stall or performance guarantee.
Unused entries remain eligible for retirement after 120 terrain draw calls.

Missing external editor-camera settings now use embedded/default camera state
instead of aborting the open. Asset inventory skips dangling or vanished entries;
permission and other filesystem failures still report errors. Missing packed
asset sidecars reported as ENOENT are treated as missing references during scene
repair. After terrain payloads load, missing layer textures/materials, lightmaps
and foliage references are also cleared before preload. Explicit Save persists
repaired terrain assignments; no automatic deletion/overwrite is performed.
Stale optional ExportAssets entries do not block scene-only preload, while a
full export retains its strict missing-include checks. This is not recursive
repair of every external source-model dependency or every existing asset format.

These follow-ups were source-reviewed only: no build, tests or GPU reproduction
was run, so they do not establish that every reported flashing scene is fixed.

### Editor open is independent of Play preload

Project opening no longer runs mandatory Play dependency traversal/GPU preload
or a synchronous warm render before publishing the editable world. That gate
could still reject a valid scene when an existing model/prefab/material referred
to a removed dependency, despite pruning direct missing scene references.
The editor now decodes and repairs direct assignments, loads terrain through its
error-contained update path, and opens the scene with normal demand-loaded
rendering/fallbacks. Assets can appear progressively after open. Existing source
model members are not imported synchronously just to check whether the editor
may open; failed imports are handled by their normal resource consumers.

Play/export keep their separate validation/preload requirements. Broken project
syntax, unsupported versions, invalid hierarchy and unsafe project roots still
fail. Missing direct references are removed in memory and persist on explicit
save; this does not rewrite all nested dependency files or automatically delete
files. No tests/builds or reproduction of the reported project were run.

The direct-reference cleanup also covers particle/decal/light-shaft textures,
water mesh assignments, light cookies and missing light-bake manifests. Cleared
light-shaft textures disable the baked-texture selection. Repaired editor scenes
are marked unsaved using their pre-repair content signature, making the cleanup
visible rather than treating it as already saved. Source files are changed only
through explicit Save.

### Preview and inspector stability follow-up

Terrain render paths now retain one another's recent caches when switching
between scene/game/asset-preview worlds. Empty preview worlds no longer clear
scene terrain buffers. Deferred initial layered-terrain uploads use the reusable
immediate buffer until residency is admitted, avoiding temporary geometry holes.
This correctness fallback can increase synchronous CPU/upload work while loading;
textures can still arrive progressively and real GPU appearance is unvalidated.

Script/text previews use bounded reads independently of thumbnail inventory,
GPU-generation throttling and disk thumbnail writeback. Their cache no longer
invalidates merely because an unrelated model import revision changes. File
metadata polling still refreshes edited text.

The Hierarchy search clear button appears only for nonempty input. Object Tag
and Layer selectors share a row. Inspector/add-component labels use FPS Camera
and TPS Camera (serialized/API names are unchanged). Script headers now offer
Remove in their context menu, with removal deferred until field drawing ends.
No builds or tests were run for these changes.

### Camera selection and typed script suggestions

Camera components expose **Set Active Camera** directly in the inspector, using
exclusive camera activation (other cameras are deactivated). The active camera
shows its status; the context-menu activation control is still available.

Integrated script-editor suggestion prefixes are case-insensitive for globals,
keywords, engine types and members. Inserted identifiers retain their canonical
spelling; Luau itself remains case-sensitive. Engine member suggestions now use
the same checked-in Luau declarations as the external tooling, embedded at CMake
configuration time. Members work with `.` and `:`. Examples:

```lua
local target: GameObject? = nil
-- target: suggests GameObject methods
local body = self:getComponent(RigidBody)
-- body. suggests RigidBody fields and methods
local other = GameObject.find("Target")
-- other: suggests GameObject methods
local alias = body
-- alias. inherits the recognized body type
```

Optional annotations, casts such as `nil :: GameObject?`, typed parameters,
common object factories, component lookups, simple aliases and recognized
one-step member return types are supported. Comments/string literals are masked
before scanning assignments. Unknown reassignments clear inferred types rather
than retaining stale suggestions. Only declared members are offered for known
engine receivers; unknown receivers do not get arbitrary global methods.

This is a lightweight preceding-source inference pass, not a Luau language
server: nested scope/control-flow, user-defined type aliases, arbitrary tables,
complex call chains and generic expression inference are not fully analyzed.
Optional values still need runtime nil checks. No builds or tests were run.

### Automatic script fields and quieter panels

Exposed script fields now appear automatically when a Script component is open.
The manual inspect and per-field override buttons are removed. Unedited values
remain source defaults, so simply selecting an object does not save every
field's current default into the scene. Editing a value creates its saved
instance assignment. Right-click the field row for **Reset to source default**.
Existing compatible saved values remain intact. Changed declaration/reference
types discard incompatible saved values. Source metadata is checked at most
every 500ms while visible, parsed only when changed, and never executes code.
Errors remain visible. Script removal is available through the header menu.

Built-in palettes share consistent padding, spacing, rounded inputs/popups,
scrollbar sizing and readable disabled text; palette colors remain distinct.
Custom imported themes can still supply their own style values. Long static
instructions across Inspector, terrain, navigation, animator, input, export,
lighting, occlusion and profiler panels are now hover-help popups rather than
paragraphs in working panels. Essential errors, status and empty states remain
inline. These changes are source-reviewed only: no builds, tests, screenshots or
interactive UI validation were performed.


## Moving and copying asset selections

Select assets with Ctrl-click, Shift-click ranges, or Ctrl+A in the Assets browser.
Ctrl+X cuts the selected standalone files/folders and Ctrl+C copies them; navigate
to the destination and use Ctrl+V, or right-click a folder and choose Paste into
folder. Drag a selected file/folder onto a folder to move the selection; hold Ctrl
when dropping to copy instead. Dropping on browser blank space targets the current
folder. Drops onto scene/inspector targets retain the existing single-asset payload.

Selected descendants of an already selected folder are transferred only once.
Virtual embedded model members are not independent files and are excluded; transfer
the owning model instead. Existing destination names are preserved through unique
suffixes; a move into the same parent is a no-op. Folders cannot be transferred
inside themselves. Moves use the existing project/world reference-rebasing path,
and all moved paths notify open animation editors. Copies retain references to
other original assets outside their own copied tree. Batch operations are not
transactional: if a later item fails, completed transfers remain and unprocessed
cut items stay on the clipboard for retry. Rename and Delete remain single-asset
actions; this change does not add batch trash or batch undo.

## Resizing terrain without stretching textures

In the Terrain component, edit Resize terrain and click Apply terrain size. The horizontal
footprint changes without replacing height samples or painted layer weights.
Foliage X/Z positions scale with the footprint, render/collision bounds are rebuilt,
and baked terrain lightmaps are invalidated. The terrain edit participates in the
existing Undo history; save the terrain asset to persist it.

Layer texture repeat density uses a separately saved reference span, so resizing
the terrain does not stretch albedo or normal maps. Object X/Z scale also adjusts
texture repeat density. Legacy terrain files default the reference span to their
saved geometry size, preserving their original appearance at unit object scale.
Heights and foliage instance sizes do not scale when resizing the footprint.

These changes were statically inspected/formatted only; no builds or runtime tests
were run.

### Hierarchy properties, pivots and light handles

- Center pivot now includes terrain footprint and height bounds (including transformed
  terrain descendants). Origin mode is unchanged.
- Changing Static, Tag or Layer queues a blocking confirmation: selected objects only,
  include all descendants, or cancel. Multi-selection uses the same confirmation.
- Selected point lights show a wire sphere with six range handles. Spotlights show
  four cone sides and an end circle: drag its upper dot for range or right dot for
  cone radius. Directional lights aim at visible geometry while their dot is held;
  releasing ends the gesture. Source radius remains an Inspector property.
- Right-click an individual Camera Effects header, even when collapsed, to reset
  that effect's enable flag and its parameters without resetting other effects.

### Water rendering

Screen-space water has been removed. Water uses the existing lightweight styles
(Classic through Industrial canal), without scene-colour/depth snapshots or traced
refraction/reflections. Saved style 8 selections migrate to Classic on load.
Engine shaders still compile automatically when initialized.

### Named script components

GameObjects can carry multiple Luau scripts. Each appears directly in the Inspector
as `ExampleController (Script)`, with its own exported fields and enable/remove
context menu; the old empty **Script** component/picker is no longer offered.
Use **Add Component > Scripts** for a case-insensitive A–Z list of source names, or
drop a `.luau`, `.lua`, or `.ls` asset into the object's Inspector. The asset browser's
**Attach Script to selected object** action appends rather than replaces scripts.
The **Open script** button uses the configured script editor.

Scripts on the same object must have distinct filename stems so named script
component lookups stay unambiguous. An already-attached name is disabled in the
menu. Each attachment has an independent VM, overrides, enable state and lifecycle;
object collision, mouse, timer, audio, animation and navigation notifications reach
all enabled attachments. Callback order is unspecified. Existing runtime execution
limits still apply (128 live script entries; up to 64 attachments per object).

Scene JSON version 33 writes all attachments and accepts legacy single-script
objects when loading. Older editors cannot open version 33 scenes. Undo, object
copying, prefab instantiation, reference remapping, asset moves and missing-script
pruning cover all attachments. The native `LuauScript` storage and legacy generic
script API remain for backward compatibility; their path/fields access refers to
the first attachment, while named script lookups resolve individual scripts.

Validation: formatting and static diff inspection only; no builds, tests, script
execution, or runtime runs performed.

### Terrain component, editor zoom and light LOD

All terrain sculpt/paint, grass/tree, asset save/load, heightmap import and resize
controls now live directly in the Terrain component. There is no Terrain tools
window or dock tab. Collapsing the component stops its brush. With the brush off,
four blue surface-edge handles move only the selected perimeter row. Interior
geometry, heights, other sides, and foliage positions are not scaled. Inward
movement stops just before the adjacent row to prevent inverted cells. Edge
extents persist with the terrain, participate in Undo/Redo, update collision and
picking, and invalidate stale lightmaps. Nonuniform edge geometry uses the
chunked terrain renderer rather than the uniform-grid CDLOD path. The numeric
**Apply terrain size** control remains a separate whole-terrain scaling operation.

River curve points are under a collapsed **Curve points** dropdown. Expand it to
show/edit all points and add/remove points.

In the script source editor, **Ctrl++ / Ctrl+-** (including keypad +/-), or **Ctrl +
mouse wheel** over the source, changes the code font from 8 to 48 pixels. The zoom
is shared by open script tabs for the current session; it does not change other
editor fonts or source text.

Project script filename stems are suggested as component types, with exported
fields and plain global functions offered as members. Names must be valid Luau
identifiers, and cannot replace built-in globals/types. For example, when
`FPSController.luau` is attached to the object:

```lua
local fps: FPSController = self:getComponent(FPSController)
-- Equivalent lookup: self:getComponent("FPSController")
```

The annotation is authoring information, not automatic instantiation. A lookup
returns nil if that script is absent or disabled. Script calls retain the existing
cross-VM scalar-only bridge restrictions. Suggestions use saved source, refreshed
with the script browser; they are not full cross-file semantic analysis.

Point/spot **Light LOD** is enabled by default, with per-light opt-out and editable
light/shadow cull distances. Distances start outside the influence sphere, so lights
still covering the camera are not culled. Shadow quality drops at 50% and 75% of its
LOD distance, then realtime shadows stop; light intensity fades smoothly over the
last 20% of its cull distance. Directional lights and baked lightmaps are unchanged.
LOD is evaluated per camera without mutating authored light settings. JSON version
34 preserves these settings and continues to load earlier scenes.

Only formatting/static checks were performed for these changes. No build, shader
compilation, script execution, tests or runtime verification was run.

### Script file actions and desktop launching

Script Editor is opened from **Windows > Script Editor**; its old Settings
code-editor selector has been removed. In the script file tree, use the context
menu or **F2** to rename and **Delete** to move a script to Trash through the Assets
operation/history path. Rename/delete require saving or closing a dirty tab first.
Clean tabs follow file/folder renames and close when their files disappear.

Help searches packaged/generated offline HTML documentation and falls back to the
GitHub manual if it is missing. Linux launching uses `xdg-open` / `gio open`, with
SDL URL handling as a final fallback; Windows file-manager actions use
Explorer. Linux file reveal opens the containing directory. Desktop helper
startup errors are surfaced, but a helper accepting a request is not proof that a
browser/file-manager window opened (desktop/session configuration still matters).

Standalone Mesh LOD generation first preserves borders, then retries with movable
borders and a 5% extent-relative error limit if reduction stalls. Attribute seams
remain split; streamed/chunk LOD borders remain locked. Levels must decrease in
index count. Irreducible/tiny meshes are a successful no-op, not an exception, and
existing LOD assignments are kept. This does not guarantee requested percentages
for every topology or add destructive seam welding.

### Baked-only static point/spot sources

A Static point/spot light with an accepted bake manifest and available, nonempty
direct atlases is now omitted from realtime light gathering. It does not consume
realtime light/shadow slots, re-light dynamic receivers, add realtime specular, or
modify the baked atlas through a moving realtime shadow mask. Both render gathering
and shadow-streaming demand use this rule; meshes, terrain and foliage share the
resulting light list. Directional-light mixed behavior is unchanged.

Unbaked lights, Dynamic mode, and missing/unreadable/unsupported manifests or
missing direct atlases retain realtime fallback. Bake availability is cached for
one second per manifest and project. Legacy `@legacy` markers without a specific
manifest retain the older receiver-specific path until rebaked. Baked snapshots
stay static when their source is moved; rebake to update their illumination.

Validation was formatting/static inspection only. No build or runtime test was run.


### Component gizmo icons

Level displays fixed-size, transparent Aero-style component artwork. In **Settings →
Component Gizmo Icons**, independently toggle **Show icons in Level** (default on)
and **Show icons in Game** (default off), set **Icon opacity** (0–1), and set
**Icon size** (8–128 screen pixels; default 36). These preferences persist across
sessions without changing project files. Game visibility covers both docked and
detached editor Game views; these editor overlays do not enter exported players,
render targets, or camera preview images. The selected-camera occlusion preview
suppresses the icons so they do not obscure its visibility inspection.

Supported components: ParticleSystem, AudioSource/AudioListener, Terrain, Timer,
Animator, Animation, Camera, RigidBody, NavMeshAgent, NavMeshObstacle, Laser,
PointLight, SpotLight, DirectionalLight, Vehicle, and Raycast. An entity uses its
first supported component in Inspector order. If it has none, it uses the first
supported descendant in depth-first hierarchy order. The icon stays at that
**descendant's world position**, never the parent's pivot; inherited copies of
the same source component are drawn only once. Icons are screen-space editor
markers (visible through geometry), clipped to the view, hidden behind the
camera/outside its near/far planes, and dimmed for inactive objects. Range,
frustum, collider and transform handles remain independent.

The selected artwork lives in `data/editor/gizmos/` as compact 256×256 RGBA PNGs,
loaded directly and lazily, without asset-thumbnail generation. Particles uses a
temporary vector sparkle because neither proposed particle design was selected.
Missing icon artwork falls back to a simple marker rather than breaking the view.


### Tolerant OBJ material loading

OBJ geometry no longer fails because an optional MTL or texture is missing, uses
an absolute exporter path, or names an unknown material. The loader accepts
existing companion paths inside the source directory (including parser-prefixed
absolute MTL paths), normalizes backslashes, and tries the basename beside the
model for stale author-machine paths. Nested MTL-relative textures are also
considered. Unavailable materials fall back to the default; missing texture maps
fall back to material colour. Out-of-range optional normal/UV indices regenerate
normals or use empty UVs rather than discarding valid triangles.

This does not grant arbitrary filesystem access: external absolute references,
traversal and symlinks are never followed. Core geometry corruption, invalid
position indices, source-file read failures and count/size/allocation safety
limits still fail explicitly.


### River insertion from either side

The River component's **Curve points** section has **Add at start** and **Add at
end**, plus **Insert before** / **Insert after** beside every point. Interior
insertions use the midpoint of adjacent control points; endpoint insertions
continue the first or last segment. Scene curve editing exposes **+ Start** and
**+ End**, and the point context menu offers insertion on either side.
Shift-clicking empty Scene space extends whichever visible endpoint is closer
on screen, using that endpoint's height plane. Point limits (2–64), local-space
coordinates, drag controls and Undo/Redo remain unchanged.

### Terrain tree prefabs and colliders

In **Terrain → Trees**, **Tree mesh / prefab** accepts `.prefab` as well as model
and mesh assets. Paint and Shift-erase work with the same terrain placement
records, and prefab assignments/positions save with the `.terrain` asset.

Prefab trees are expanded into derived scene hierarchies in the editor and the
exported player. They follow the terrain surface, asymmetric edge geometry,
terrain transforms, placement yaw/random scale and prototype width/height.
The source prefab's root translation is treated as editor placement and removed;
its root rotation/scale and descendant offsets remain authored. Prototype tint
multiplies mesh material colour. Edit the **source prefab** to change its meshes
or colliders; saved prefab changes are picked up on a one-second refresh.

**Only authored colliders are used.** A Collider on the prefab root or any child
participates in the regular physics path with its settings and transform. A
prefab without a Collider receives none automatically. The tree wrapper itself
has no Collider. Other prefab components, including rigid bodies and triggers,
keep their normal semantics. Mesh-collider restrictions still apply.

Derived trees are managed by their terrain: they do not clutter the Hierarchy,
receive component icon overlays, or get saved as duplicate independent objects.
Painting, erasing, prototype edits, terrain removal and Undo/Redo reconcile the
derived hierarchies and their physics bodies. Nested terrain components inside a
tree prefab do not recursively expand more prefab forests.

Prefab trees use regular scene rendering and compatible GPU-instancing batches,
not the simplified foliage shader. Assign **Trees** materials in the source
prefab for two-sided leaf cutouts and normal maps. The foliage **Draw distance**
control is disabled for prefab prototypes: their physics is not culled by camera
distance. Direct model trees and grass keep their existing lightweight instanced
foliage path. Prefabs cost ordinary scene entities/bodies; large forests populate
incrementally (up to 16 new prefab hierarchies per update) and remain subject to
existing scene-object and physics capacity limits. Missing/invalid prefabs show
a Terrain tree warning without invalidating the terrain itself.

### Automatic terrain-tree LOD baking and wind

Terrain mesh trees and rigid mesh members of terrain tree prefabs automatically
request three non-destructive geometry LODs as they become distant. Baking runs
on the shared CPU worker pool; GPU uploads are limited to one LOD per view/frame
for each rendering path. Instances are grouped by distance/radius (10, 25 and 60)
and continue using available higher-detail geometry while a bake is pending.
Original meshes remain in use for physics, picking and shadow geometry. Animated,
lightmapped and streamed prefab members retain their existing rendering/LOD path.

The baker targets 65%, 35% and 15% of the original triangles, with increasing
geometric error limits. It locks open borders/UV seams and rejects major surface
area loss to protect alpha-card canopies. These are targets, not guaranteed
reductions: leaf-card-only or already-simple trees may keep the original mesh.
Inputs are limited to 300,000 vertices per mesh. Source-content-addressed results
are cached under `.cache/tree-lods` (up to 256 cache files); source assets and
explicitly authored colliders are never modified. There is no impostor bake or
cross-fade in this implementation.

Add **Wind** in an object's Inspector to enable global visual foliage motion.
The first enabled Wind on an active object controls terrain grass, mesh trees,
terrain-prefab mesh members and objects using the Trees material shader. With no
active Wind, foliage does not sway. Set horizontal direction with `directionX`
and `directionZ`; `strength`, `speed`, `frequency` and `turbulence` control coherent
world-space gusts. `grassStrength` and `treeStrength` adjust the two responses.
Wind is visual only: terrain placements and authored colliders remain stationary.
Prefab tree shadow silhouettes follow wind; custom terrain foliage retains its
existing shadow behavior.

Wind is saved with scenes/prefabs, participates in copying and undo, and is
available in Luau:

```lua
local wind = self:addComponent(Wind)
wind.directionX = 1
wind.directionZ = 0.3
wind.strength = 1.5
wind.speed = 1.2
wind.treeStrength = 0.035
wind.grassStrength = 0.08
```

The Asset Browser displays asynchronous 128×128 texture and shaded-material
thumbnails, with bounded in-memory caching and placeholder icons while pending.
Model/prefab thumbnails remain disabled. Explicit preview mode frames the material
sphere about the origin and centers the preview image in the available space.

### Resolving export path conflicts

An export reports every conflicting exported path, including the first file in
each case-insensitive collision group. The Export Game window shows checkboxes
and editable replacement filenames for project assets. Leave the file to keep
unchecked, select the duplicate(s), then use **Rename selected** or **Delete
selected...**. Delete requires a second confirmation, moves files to system Trash,
and supports editor undo/redo. Renaming uses the Asset Browser's existing
reference-remapping logic and refuses a destination that would create another
case-insensitive collision. Re-export after resolving conflicts to validate the
new file set. Engine and Settings conflicts are listed read-only: repair their
source folders instead of deleting engine files from the export dialog.

Known browser file changes (delete/restore, rename, copy and successful imports)
now carry path-scoped cache invalidation. Unaffected resident models, materials,
textures and foliage stay loaded. Filesystem-only undo/redo does not restore the
whole ECS world or reset physics. A project switch or an untracked/broad legacy
asset revision still uses safe full-cache invalidation; that is not a level load.

Saving a prefab updates its template and linked instances in the open level only.
It no longer decodes and rewrites every other saved level. Those other levels
retain their explicitly saved instance snapshots and overrides; saving a prefab
is not an implicit cross-level migration.

Engine license notices are aggregated verbatim into the exported readable
`<GameName>_Data/LICENSES.txt` rather than also being packaged as individual runtime assets.
Case-only duplicate notice filenames from older engine installations therefore
do not block export, and both notice contents are retained. Actual runtime asset
path conflicts still require resolution in the conflict list.
