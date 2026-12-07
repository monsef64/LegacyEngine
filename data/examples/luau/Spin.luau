-- Attach to a GameObject with Transform.
speed = 90

function onStart()
    print("Started " .. self:getName())
end

function onUpdate(dt)
    self:translate(speed * dt, 0, 0)
end

function onDestroy()
    print("Stopped")
end
