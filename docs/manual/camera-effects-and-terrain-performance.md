# CameraEffects, Scene zoom, and terrain performance

No automated tests are added/run. A successful Linux build does not validate GLSL,
Windows/MinGW runtime behavior or frame-time gains; use the checks below.

## Scene scroll zoom

Scene's toolbar now has a **Scroll zoom** multiplier (0.1x–5x). It scales ordinary
vertical-wheel zoom only: horizontal pan and right-look/Alt camera speed controls
keep their previous behavior. The multiplier persists in Editor Settings; older
settings files default to 1x. It does not change the game camera or input bindings.

## CameraEffects

Select an object with a Camera and use **Add Component > CameraEffects**. It can
be stored on any object, but renders only when that object's Camera is drawn.
The Game view/window and selected-camera preview apply it; the editor freecam,
asset thumbnails, GUI, gizmos and debug collider overlays are not post-processed.

The component defaults to enabled with **all individual effects off**. Without an
active effect the renderer takes its original path: no effect target allocation
or fullscreen draw. Targets are allocated lazily and retained for reuse (up to
two camera/view keys per Renderer), including separate Game/preview histories.
Most effects combine into one full-resolution pass; bloom alone adds three
half-resolution passes. Shader uniform locations and terrain locations are cached.

| Effect | Fast implementation / controls |
| --- | --- |
| Bloom | HDR bright extraction, half-resolution separable Gaussian blur; intensity and threshold |
| Color grading | Analytic exposure (stops), contrast, saturation, temperature; no LUT allocation |
| Vignette | Analytic radial attenuation; intensity |
| Depth of field | Six depth-weighted color taps, radius capped at six pixels; focus distance/range and strength |
| Motion blur | Four camera-reprojection color taps, clamped screen velocity and frame-time normalization; strength |
| Film grain | Procedural animated noise; intensity |
| Chromatic aberration | Two extra radial color-channel taps; strength |
| Anti-aliasing | Single-frame directional FXAA filter with early-out on low-contrast pixels; no TAA history or MSAA |
| Ambient occlusion | Six depth samples, reconstructed surface normal, screen radius capped at 32 pixels; world radius and intensity |

Effects capture the camera into an HDR color + sampleable depth/stencil target,
then composite to its original viewport. Depth is copied back for overlays.
Bloom targets allocate only when bloom contributes. Two fixed-quality view caches
avoid per-frame resize thrashing between Game and camera-preview resolutions;
additional views evict the least-recently-used entry. Costs scale with resolution
and selected effects, so enable only what you need. No FPS guarantee is implied.

### Limits

- Motion blur uses **camera motion only**, not skinned/object velocity buffers.
  Resize, long gaps, and large camera matrix changes reset its bounded history.
- DOF is a small-radius screen-space approximation, not cinematic bokeh. Focus is
  based on distance from the camera, rather than a physical thin-lens model.
- AO/DOF/motion blur use opaque depth; transparent particles/surfaces do not supply
  their own depth/velocity. Disocclusion, screen-edge and depth-boundary artifacts
  are possible. AO is not GI and cannot see offscreen geometry.
- FXAA may soften detail; it does not provide temporal/shimmer reconstruction.
- Color grading is parameter-based, not a custom LUT editor. The final standard
  output framebuffer clamps highlights as before; bloom extraction happens in HDR.

Attach this to the same Camera object:

## Terrain changes

- Frustum-cull CPU chunk bounds **before** GPU-cache lookup/allocation. Looking
  away no longer allocates invisible chunk geometry or evicts visible chunks.
- Cache conservative bounds in heightfield data. Only height-dirty chunks rescan
  their heights; paint edits do not recompute bounds. Neighbor-normal invalidation
  and collision updates retain their existing behavior.
- Use squared-distance LOD comparisons and cached shader uniform locations.
- Skip texture-bombing albedo/normal work for zero-weight layers. Derivatives remain
  unconditional/explicit for stable mip selection around blend boundaries.
- Keep the GPU cache at 256 chunks, but recycle already-submitted entries if all
  are used in a view instead of silently skipping remaining visible terrain.
  More than 256 simultaneously visible chunks may still cause upload churn;
  there is no claim that arbitrarily large scenes are free.

## Inspector and scripting updates

Camera effects are now individually expandable in the Inspector; expand an effect to
find its Enabled switch and parameters. Right-click individual numeric, boolean,
color and enum controls for Copy/Paste (the OS clipboard uses JSON values).
Component-header reset and component-copy context actions remain available.
Asset selection has an explicit **View: List / Grid** choice.
Camera near clip cannot be smaller than **0.020** metres.

Night vision uses `nightVision`, `nightVisionMode` (0 green, 1 infrared-style),
and `nightVisionIntensity` (0..1). Infrared is a false-color luminance visualization,
not a temperature simulation or a way to see through geometry. Nausea uses `nausea`,
`nauseaIntensity` (0..1) and `nauseaSpeed` (0..5). Both effects default off and share
the existing final postprocess pass, without extra render targets.

The Scene viewport supports right-mouse freecam, wheel zoom/speed and Alt-orbit
while Play runs. It does not move the gameplay camera. Script input is suppressed
while looking around the Scene viewport.

### Additional manual checks

Scene/Inspector editing is allowed in Play, including transforms, components,
creation, duplication, deletion, parenting, model/prefab drops and terrain sculpting.
These edits are temporary: Stop restores the pre-Play world, selection, editor
camera and edit-mode history. Scene/project saves and autosave are blocked in Play.
Disk-writing asset authoring (material/model import settings, scripts, animation
assets, terrain save and lighting/profile bakes) is disabled rather than silently
writing temporary runtime edits into shared project assets. Scripts/physics may
overwrite a runtime value again on the next tick; pause to inspect it steadily.
Runtime undo/redo remains unavailable; edit-mode history is preserved.

## Fog and color fades

Add **Fog** through Inspector > Add Component. It affects both Scene and Game,
using scene depth and exponential distance attenuation. The first enabled, active
Fog in entity order wins; a Transform is not required. Color is RGB 0..1, density
is 0..10 inverse metres, start is nonnegative, and end must exceed start (up to
1,000,000 metres). Distance is capped at end, including sky pixels. Density zero
is clear. Fog shares the final postprocess pass, independent of CameraEffects'
master switch, and is saved with the scene in Edit mode.

Fade controllers bind to the active camera at creation; they do not follow later
camera switches. Controllers for the same camera share its fade state. Creation
sets its color but does not start the fade. Start/stop reverse smoothly from current
opacity, accept 0..3600 seconds (default 1), and zero snaps immediately. Pause freezes
progress. Fades are transient, rendered after fog/effects, and are not serialized.
They do not prevent input or hide editor/debug overlays.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
