# Blood and Explosion particle presets

Select a ParticleSystem in the Inspector and choose **Blood** or **Explosion**
from Preset. Both replace the current particle settings, clear existing particles,
and use one-shot bursts with no continuous emission. Sprite sheets and collision
remain off by default. They reuse the bundled sprites; no texture import is needed.

- **Blood**: 60 small red alpha-blended droplets, cone emission, gravity and a dark fade.
  This is a particle effect, not a persistent decal or surface-staining system.
- **Explosion**: 140 additive fire particles emitted in all directions, expanding
  and slowing rapidly as they fade. It does not apply damage, forces or sound.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
