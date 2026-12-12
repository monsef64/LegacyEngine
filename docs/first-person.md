# Character controllers and FPS cameras

## Scene setup

1. Create a Character Controller in the editor. Its owner needs **Transform** and
   **CharacterController**. An upright capsule **Collider** is added if none exists;
   a positive, uniform Transform scale is recommended. A **RigidBody is not
   required**: the controller is simulated as a Jolt `CharacterVirtual`.
2. Place the capsule above a collidable floor and check collision layers. If the
   owner already had a RigidBody, attaching CharacterController removes it; old
   saved scenes that still contain both use the virtual controller and ignore the
   legacy RigidBody.
3. Add a **child** object at eye height. Give it **Camera** (Active) and **FPSCamera**.
   Parent it to the character through Hierarchy. Disable Is freecam and enable Mouse
   look on FPSCamera. Native look rotates the character's yaw and camera's pitch.
   Do not rotate the capsule with pitch or translate it from the movement script.
4. Add an AudioListener to the camera if scene audio is needed.
5. Attach [CharacterFPS.luau](../data/examples/luau/CharacterFPS.luau) to the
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
finite within -1..1. Y intent is ignored. The native controller rotates intent into
world space, normalizes diagonals, applies speed/sprint and advances its virtual
capsule at fixed physics steps. **Do not multiply by dt.** Continue submitting zero
intent when no movement actions are held; the last command otherwise persists. Do
not use `self.translate` for character walking. CharacterController and Vehicle
should not drive the same owner.

`jump()` queues one jump attempt. Native grounded/canJump checks decide whether it
fires; repeated airborne requests do not create flight. The virtual character owns
gravity, collision response, slope handling and stair stepping. `isGrounded`,
`isJumping`, `isMoving` and `isSprinting` are read-only results from the previous
controller step when read inside FixedUpdate.

## Tuning and limitations

Tune speed, sprintMultiplier, jumpSpeed and canMove/canJump/canSprint in Inspector
or through the component properties. `groundProbe` is persisted and available through
component properties; it controls how far the character sticks down to nearby support.
The virtual controller supports walkable slopes up to 50 degrees and steps up to 0.4
metres. Keep the character upright and avoid
another script/native driver moving its Transform each step. Tall risers can block
movement; crouching and moving-platform attachment are not provided.

CharacterVirtual has no inner RigidBody, so the character is advanced directly by
Physics at each fixed step. It does not appear in ordinary rigid-body ray/overlap
queries or body contact events. Terrain, walls and other colliders remain part of
those queries as usual.

See the [component API catalog](components-scripting.md), [base API reference](scripting-reference.md)
and [Learn Luau](learn-luau.md).
