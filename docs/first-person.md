# Character controllers and FPS cameras

## Character Controller

Create a Character Controller through the editor's creation menu. It requires a
Transform, capsule Collider and positive-mass dynamic RigidBody. Place it above a
collidable floor, keep it upright, and use uniform scale. Native physics supplies
gravity and collision resolution; the controller locks unwanted physics rotation.

Inspector configures movement speed, sprint multiplier, jump speed, ground probe
and movement/jump/sprint ability gates. Ground probing uses a downward ray and
checks surface normal and vertical velocity; narrow ledges can report airborne.
The controller does not provide stairs, moving-platform attachment or crouching.

There is no automatic WASD driver for CharacterController. Its movement/jump
commands require native gameplay code: they are not yet AngelScript bindings.
Translating an owner from a script is not equivalent to commanding this controller.

## FPS Camera

Create **FPS Camera** through the creation menu, or add the FPSCamera component
through Inspector. Configure the camera and its movement/look controls there.
Its native freecam flag is independent of the Scene editor's freecam controls.
A freecam is unparented. Character linking requires a CharacterController and
matching native setup; there is no AngelScript character-linking API yet.

For a camera that should hear scene audio, add/enable an AudioListener. Activate
the intended Camera component before Play and focus Game for gameplay input.
Scene navigation remains an editor feature and does not change saved Game cameras.

## AngelScript movement lesson

For direct owner-transform movement, use the supported named input bridge:

```angelscript
void Update(float dt)
{
    if (Input::isButtonDown("MoveRight"))
        self.translate(4.0f * dt, 0.0f, 0.0f);
}
```

Define MoveRight in Project > Input Settings and attach the script to an object
with a Transform. This example does **not** implement a collision-aware first-person
controller, mouse look, jumping or a camera constructor.

See [Learn AngelScript](learn-angelscript.md) and the [API reference](scripting-reference.md).
