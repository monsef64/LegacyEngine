# Audio and input

## Audio authoring

Add an AudioSource to an object, choose an imported clip, and configure volume,
pitch, pan, distance, spatial blend, looping, mute and Play on start in Inspector.
An enabled AudioListener is required for scene playback, including 2D audio.
Place it on the active camera/player. With multiple listeners, the enabled listener
with the lowest entity ID is selected. Asset previews do not need a listener.

Scene audio uses the native main-thread mixer and a bounded device playback queue.
Source/listener world positions determine spatial attenuation; the device callback
does not access GameObjects. WAV/MP3 decoding and device playback use miniaudio.
OGG and automatic Doppler/occlusion are not supported. Clips are limited to 32 MiB
encoded / 128 MiB decoded, with a 256 MiB cache and 128 voices.

Use `self:getComponent(AudioSource)` for clip/settings and native play/stop/pause/resume,
fade and one-shot commands. Add the component in Inspector first. Playback callbacks
and suspendable tasks are documented in [gameplay services](gameplay-scripting.md);
see also the [component catalog](components-scripting.md).

## Named input actions

Open **Project > Input Settings** and define actions such as `MoveRight`, `Jump`,
or `Fire`. Each digital action accepts up to three alternative keyboard, mouse,
or gamepad-button bindings. Named analog-axis bindings are not implemented.
Gameplay input follows Play/focus and text-editing gating. Missing/disabled actions
return false. onFixedUpdate uses the engine's fixed-step input edges.

```lua
function onUpdate(dt)
    if isButtonDown("MoveRight") then self:translate(3 * dt, 0, 0) end
    if isButtonPressed("Fire") then print("Fire pressed") end
    if isButtonReleased("Fire") then print("Fire released") end
end
```

`isButtonDown` means held, `isButtonPressed` is a press edge, and
`isButtonReleased` is a release edge. Define MoveRight and Fire first. The example
requires an owner with a Transform and performs direct transform movement.

## Script API scope

The three named-action functions above read digital actions. `lockCursor()` / `unlockCursor()`
requests native cursor capture/release and returns success; capture requires focused
gameplay input. Raw key, mouse, cursor and gamepad queries are also available; see the full reference.
[Gameplay services](gameplay-scripting.md) provide targeted collider mouse callbacks,
audio callbacks and suspendable waits.
The built-in FPS/TPS camera components retain their own native input behavior.

See [Learn Luau](learn-luau.md), [integration](scripting.md), and the
[complete API reference](scripting-reference.md).
