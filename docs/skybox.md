# Skybox component

Add a Skybox through the editor and choose its environment input in Inspector.
Skyboxes support six-face cubemap assets and HDR panoramas. Import the textures
before assigning them, then configure enabled state, color/exposure and relevant
native environment settings. Missing textures report asset diagnostics rather
than supplying script-side texture constructors.

A reusable `.cubemap` asset stores the six face assignments. Keep the images with
the project and distribute the complete project asset tree. Asset paths are
project-relative; full-resolution texture sampling is separate from preview
thumbnail quality. HDR/cubemap sources participate in export dependency discovery.

## Native environment controls

Skybox-colored environment illumination is optional. Configure it through the
native Skybox Inspector fields. It is a lightweight environment-lighting feature,
not a runtime reflection-probe system or full image-based lighting implementation.

## Smooth scripted crossfades

Skybox transition commands are not exposed to AngelScript yet. This heading is
retained for existing documentation links, not as a callable API promise. Configure
and preview skyboxes through the editor; do not call undocumented fade functions.

See [lighting](lighting.md), [asset workflows](editor.md), and the
[complete AngelScript bindings](scripting-reference.md).
