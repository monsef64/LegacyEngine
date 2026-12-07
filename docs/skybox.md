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

`fadeSkybox(destination, speed)` or `fadeSkybox(source, destination, speed)`
starts a smooth transition. `sky:fadeTo(destination, speed)` is the instance form.
Use the [reference](scripting-reference.md) for texture/HDR assignment methods.

See [lighting](lighting.md), [asset workflows](editor.md), and the
[complete Luau bindings](scripting-reference.md).

## HDR compression during import

Importing an individual Radiance `.hdr` file through the Asset Browser or file
drop creates a `.lehdr` panorama in the selected asset folder. The source `.hdr`
is not modified or deleted. Name collisions create a numbered asset instead of
overwriting an existing file. Folder imports retain their original source layout
and raw HDR files; import a panorama individually to create a compressed skybox.

`.lehdr` stores the original Radiance bytes losslessly in a checksummed Zstandard
stream (level 22, bounded 8 MiB window and single-worker compression). It does not
resize, tonemap or quantize the original image. Compression ratio depends on the
source; an already tightly encoded HDR may not become smaller. Failed writes do
not publish a partial asset. The format is engine-owned, not an ordinary Radiance
file; use the untouched `.hdr` in external tools.

Both `.hdr` and `.lehdr` work in the HDR panorama picker, thumbnails, asset
previews and exported projects. Raw and expanded input is limited to 64 MiB;
panoramas retain the existing 4096 x 2048 limit. Decompression rejects invalid
headers, oversized outputs, truncation, checksum failures and trailing data.

This is **disk compression**, separate from the Skybox HDR Compression checkbox
that selects packed RGB9_E5 GPU storage. Lossless disk compression does not lower
the decoded image RAM or change that GPU setting.
