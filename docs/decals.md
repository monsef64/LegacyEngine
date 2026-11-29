# Decal component

Add **Decal** from the Inspector's Add Component menu. A Transform is added if
needed. Assign a project-relative image texture using the texture field or drag
an image asset onto it. PNG with alpha is suitable for marks, signs and splashes.

The decal is a **box projector**: local XY supplies image coordinates and local Z
is projection depth. Move the box so it intersects a surface, rotate it to face the
surface and adjust Width, Height and Projection depth. Transform scaling is also
applied. Keep depth small to avoid projecting through onto unwanted surfaces.
Tint and Opacity modulate the texture. Higher Sorting order draws later for overlap;
equal orders retain ECS traversal order. Enabled and effective object activity gate
rendering. No collider, physics raycast, additional scene render or reflection pass
is needed.

Receivers are visible **opaque depth-writing geometry**, including terrain and
animated meshes. Transparent geometry, sky and particles do not receive decals.
Projection is unlit alpha blending (not a PBR material/deferred normal-map decal).
The projection box can affect multiple opaque surfaces within its depth, including
back-facing surfaces; there is no per-receiver layer or normal-angle filter yet.
Each camera copies opaque depth once when at least one visible decal exists, then
composites visible projectors. Avoid hundreds of overlapping screen-filling decals.
Decals do not write depth, cast shadows or change collision geometry.

Scene/prefab saves, duplication, undo, reset/remove and Play/Stop rollback preserve
Decal values. New saves use the version-37 legacy text schema; existing projects
remain readable. Editor assets use JSON; legacy compressed assets remain readable. Exported package chunks use Zstandard.

The Decal texture field uses the shared filtered asset picker, including packed
model textures. To make an editable standalone copy, right-click a packed texture
in the Asset browser and choose **Copy texture to Assets folder...**, then select
a folder inside the project's Assets directory. Existing files are not replaced.
The selected Decal's projector box is shown in the editor; an opaque surface must
intersect that box to receive the projected texture.

## AngelScript availability

This page describes native editor/component behavior. Typed component handles and
the supported subset of fields/commands are listed in the
[component scripting catalog](components-scripting.md). Editor tools, asset arrays
and runtime internals are not automatically reflected. See also the
[base API reference](scripting-reference.md) and [Learn AngelScript](learn-angelscript.md).
