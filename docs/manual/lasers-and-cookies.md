# Laser beams and spotlight cookies

## Laser component

Choose **Create > Laser** (also in Scene/hierarchy create context menus), or add
**Laser** to an existing GameObject. Transform is added automatically. Emission
follows local **-Z**, independent of Transform scale; dimensions are in metres.

The engine queries the first active physics collider along the beam every frame,
excluding the laser's own collider. Misses extend to Range. Scene and Game views
share the same query result; rendering another camera does not advance it.

Inspector settings:
- Enabled, RGB beam color and Intensity.
- Range, Core width, Glow width (at least Core width), Impact size.

The depth-tested additive ribbon has a bright core and softer outer glow; an
impact adds a surface-aligned radial glow and white-hot centre, offset slightly
to avoid z-fighting. It disappears on misses. The effect works without external
textures. Normal scene geometry occludes it; it does not write depth or change
ordinary material blending. Settings participate in save/load, prefabs,
subtree duplication, component copy/paste/Reset, Inspector reordering and undo.
Hit state is transient and never serialized.

Laser supports the existing component type tokens/string lookup, hierarchy
lookup, removal and exported component references. RGB reads return copies:
assign a whole table instead of mutating `laser.color.x`.

This is a visual, continuous-beam effect, **not** full volumetric scattering or
an automatically illuminating light. The impact is additive surface glow, not
a spawned PointLight. It does not apply damage, impulses, reflection/refraction,
particle sparks or decals. Raycasts inherit existing collider limitations,
including rays starting inside a collider. A laser with no collider on a visible
mesh will pass through it; add the appropriate collider. The emitter's own
collider is excluded, not all child colliders. Layered transparent effects are
not globally depth-sorted.

## Spotlight cookies

On a SpotLight select an image in **Cookie**, or drag an image from Assets onto
that field. **Clear cookie** restores an ordinary cone. Supported formats:
PNG, JPG/JPEG, TGA and BMP (up to 4096 x 4096 source pixels).

White transmits the light; black blocks it; RGB tints it and alpha multiplies the
transmission. Projection fills a square at the outer half-cone angle, clipped by
the existing circular cone/range/falloff. Images are not tiled. Local X points
right and local Y up; rolling the light rolls the cookie, including when aimed
straight up/down. Non-square images stretch into the square projection.
Shadows and cookies are independent: disable Cast dynamic shadows and the
cookie still projects. Cookies modulate both diffuse and specular light.

Cookies use the asynchronous material-image cache. A missing/pending/corrupt
image falls back to a plain spotlight, with load failures in the existing
material error reporting. Visible cookies are linearly resampled to a shared
**512 x 512, 16-layer** atlas, using just one additional OpenGL texture unit.
The existing 16 visible-light limit still applies. Texture edits reload through
the cache; asset rename/move remaps cookie references, including saved JSON.
Switching projects cannot reuse the previous project's image cache.

Static cookies participate in direct-light soft-shadow baking. Historical
multi-bounce GI atlases are still readable, but new bakes no longer generate GI.
Each unique image is decoded once per bake and sampled at the same 512px
resolution/orientation. A missing/invalid image fails the bake rather than
silently baking the wrong pattern. Cookie edits, like other static-light edits,
require an explicit rebake; existing baked lighting remains a snapshot.

Settings are saved in text v24 / JSON v18. Older supported projects without
cookies or lasers continue loading with an empty cookie/no laser. Current files
are not expected to load in older engine binaries.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
