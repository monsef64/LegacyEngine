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

AudioSource commands, playback callbacks and event waits are **not** AngelScript
bindings yet. Use Inspector/native authoring rather than undocumented script calls.

## Named input actions

Open **Project > Input Settings** and define actions such as `MoveRight`, `Jump`,
or `Fire`. Each digital action accepts up to three alternative keyboard, mouse,
or gamepad-button bindings. Named analog-axis bindings are not implemented.
Gameplay input follows Play/focus and text-editing gating. Missing/disabled actions
return false. FixedUpdate uses the engine's fixed-step input edges.

```angelscript
void Update(float dt)
{
    if (Input::isButtonDown("MoveRight"))
        self.translate(3.0f * dt, 0.0f, 0.0f);
    if (Input::isButtonPressed("Fire"))
        print("Fire pressed");
    if (Input::isButtonReleased("Fire"))
        print("Fire released");
}
```

`isButtonDown` means held, `isButtonPressed` is a press edge, and
`isButtonReleased` is a release edge. Define MoveRight and Fire first. The example
requires an owner with a Transform and performs direct transform movement.

## Script API scope

The three named-action functions above are the current Input namespace. Raw key,
mouse-axis, cursor-lock and gamepad-axis functions are not exposed to AngelScript.
Targeted mouse callbacks, audio callbacks and suspendable waits are not available.
The built-in FPS/TPS camera components retain their own native input behavior.

See [Learn AngelScript](learn-angelscript.md), [integration](scripting.md), and the
[complete API reference](scripting-reference.md).
