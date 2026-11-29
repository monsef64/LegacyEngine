-- Attach to a GameObject with Transform.
global number speed = 90

function onStart()
    print(`Started {self:getName()}`)
end

function onUpdate(dt)
    self:rotate(0, speed * dt, 0)
end

function onDestroy()
    print("Stopped")
end
