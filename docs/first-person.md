# Character controllers and FPS cameras

## Scene setup

1. Create a Character Controller in the editor. Its owner needs **Transform**,
   **CharacterController**, an upright **capsule Collider**, and a positive-mass,
   nonkinematic **RigidBody** with gravity enabled. Use uniform positive scale and
   place the capsule above a collidable floor. Check collision layers.
2. Add a **child** object at eye height. Give it **Camera** (Active) and **FPSCamera**.
   Parent it to the character through Hierarchy. Disable Is freecam and enable Mouse
   look on FPSCamera. Native look rotates the character's yaw and camera's pitch.
   Do not rotate the capsule with pitch or translate it from the movement script.
3. Add an AudioListener to the camera if scene audio is needed.
4. Attach [CharacterFPS.as](../data/examples/angelscript/CharacterFPS.as) to the
   **character owner**, not the camera. No components are automatically created by
   `GetComponent(@controller)`; a missing component assigns null and returns false.

## Input Settings

Define these named digital actions in **Project > Input Settings**:

| Action | Suggested binding |
| --- | --- |
| MoveForward | W |
| MoveBackward | S |
| MoveLeft | A |
| MoveRight | D |
| Sprint | Left Shift |
| Jump | Space |
| CaptureMouse | Left mouse button |
| ReleaseMouse | Escape |

Press Play, focus Game, then click to capture the cursor. Escape releases it. Capture
requires focused gameplay input and is not forced from a global initializer/Awake.
Scene navigation/freecam controls are separate from the saved FPS camera.

## Controller movement script

```angelscript
CharacterController@ controller;

void Awake()
{
    self.GetComponent(@controller);
    if (controller is null) print("Missing CharacterController");
}

void Update(float dt)
{
    if (Input::isButtonPressed("CaptureMouse")) Input::setMouseLocked(true);
    if (Input::isButtonPressed("ReleaseMouse")) Input::setMouseLocked(false);
}

void FixedUpdate(float dt)
{
    if (controller is null || !controller.isValid()) return;
    Vector3 direction;
    if (Input::isButtonDown("MoveForward")) direction.z -= 1.0f;
    if (Input::isButtonDown("MoveBackward")) direction.z += 1.0f;
    if (Input::isButtonDown("MoveLeft")) direction.x -= 1.0f;
    if (Input::isButtonDown("MoveRight")) direction.x += 1.0f;
    controller.move(direction, Input::isButtonDown("Sprint"));
    if (Input::isButtonPressed("Jump")) controller.jump();
}

void Destroy()
{
    if (controller !is null && controller.isValid()) controller.stop();
    Input::setMouseLocked(false);
}
```

`move` supplies **owner-local unit intent**, not metres/frame. Each axis must be
finite within -1..1. Y intent is ignored. The native controller rotates into world
space, normalizes diagonals, applies speed/sprint and sets horizontal body velocity
at fixed physics steps. **Do not multiply by dt.** Continue submitting zero intent
when no movement actions are held; the last command otherwise persists. Do not use
`self.translate` for character walking. CharacterController and Vehicle should not
drive the same owner.

`jump()` queues one jump attempt. Native grounded/canJump checks decide whether it
fires; repeated airborne requests do not create flight. Vertical gravity remains
under physics. `isGrounded`, `isJumping`, `isMoving`, `isSprinting` are read-only
results from the previous controller step when read inside FixedUpdate.

## Tuning and limitations

Tune speed, sprintMultiplier, jumpSpeed, groundProbe and canMove/canJump/canSprint
in Inspector or through the component properties. Keep the body upright and avoid
another script/native driver overwriting its velocities each step. Native ground
probing checks a downward ray, surface normal and vertical velocity; narrow ledges
can report airborne. No stairs, crouching or moving-platform attachment is supplied.

This change bridges existing native behavior; native graphical movement/feel still
needs Play verification on the target platform. See the [component API catalog](components-scripting.md),
[base API reference](scripting-reference.md) and [Learn AngelScript](learn-angelscript.md).
