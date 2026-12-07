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
    if isButtonDown("MoveForward") then z = z - 1 end
    if isButtonDown("MoveBackward") then z = z + 1 end
    if isButtonDown("MoveLeft") then x = x - 1 end
    if isButtonDown("MoveRight") then x = x + 1 end
    controller:move(x, z)
    controller:sprint(isButtonDown("Sprint"))
    if isButtonPressed("Jump") then controller:jump() end
end

function onDestroy()
    if controller then controller:move(0, 0) end
    unlockCursor()
end
