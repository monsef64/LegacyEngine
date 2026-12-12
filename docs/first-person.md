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
4. Attach [CharacterFPS.luau](../data/examples/luau/CharacterFPS.luau) to the
   **character owner**, not the camera. No components are automatically created by
   `self:getComponent(CharacterController)`; a missing component returns `nil`.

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
requires focused gameplay input and is not forced from a global initializer.
Scene navigation/freecam controls are separate from the saved FPS camera.

## Optional RML HUD

A static tactical overlay starter is in [`data/examples/ui`](../data/examples/ui/README.md).
Copy `FPSHud.rml` and `FPSHud.rcss` together into `Assets/UI`, then add a Canvas
component and assign `UI/FPSHud.rml`. The document links its neighboring RCSS file.
The shown health, ammo, objective and radar values are illustrative; arbitrary RML
Canvas elements do not currently have a live Luau data bridge.

## Controller movement script

```lua
-- Attach to the character owner, not the child Camera + FPSCamera.
local controller

function onStart()
    controller = self:getComponent(CharacterController)
    if not controller then print("Missing CharacterController") end
end

function onUpdate(dt)
    if isButtonPressed("CaptureMouse") then lockCursor() end
    if isButtonPressed("ReleaseMouse") then unlockCursor() end
end

function onFixedUpdate(dt)
    if not controller then return end
    local x, z = 0, 0
    if isButtonDown("MoveForward") then z -= 1 end
    if isButtonDown("MoveBackward") then z += 1 end
    if isButtonDown("MoveLeft") then x -= 1 end
    if isButtonDown("MoveRight") then x += 1 end
    controller:move(x, z)
    controller:sprint(isButtonDown("Sprint"))
    if isButtonPressed("Jump") then controller:jump() end
end

function onDestroy()
    if controller then controller:move(0, 0) end
    unlockCursor()
end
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
[base API reference](scripting-reference.md) and [Learn Luau](learn-luau.md).


## Small contact hops on raised surfaces

Character-controlled rigid bodies now use zero restitution. While the capsule
remains within two centimetres of walkable support, small upward contact lift
(up to 0.75 m/s relative to the supporting body) is suppressed unless a commanded
jump is ascending. Downward motion and larger external impulses are preserved;
commanded jumps track ascent separately from solver-generated lift. This is a
conservative anti-bounce adjustment, not a new stair-stepping/teleport controller.
It has not been compiled or runtime-verified against stair fixtures.

### Foot support and slope ascent

Ground detection now combines a slightly inset foot-sphere sweep with five
centre/offset rays. Rounded foot offsets account for capsule/sphere curvature;
wall/riser contacts steeper than 50 degrees are not walkable ground. Contact
micro-lift correction uses moving-support Y velocity and expected slope ascent,
while commanded jumps and larger launches remain exempt. Runtime-only remembered
slope ascent is removed when leaving a crest so it is not carried into a ballistic
hop. This remains a rigid-body controller, not a CharacterVirtual/teleporting
step-up solver; tall risers can still block movement.

These changes have only been statically inspected and formatted. Stair traversal,
slope transitions, jump arcs and moving platforms require runtime verification;
no builds or tests were run here.
