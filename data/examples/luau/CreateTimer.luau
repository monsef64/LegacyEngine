-- Attach this Script to any GameObject. It creates a native Timer component.
local timer

function onStart()
    timer = self:getComponent(Timer)
    if not timer then
        timer = self:addComponent(Timer)
    end
    timer.duration = 2
    timer.loop = true
    timer.autoStart = false
    timer:start()
end

function onTimerTimeout()
    print("Two seconds elapsed")
    -- timer:pause()   -- freeze the current countdown
    -- timer:resume()  -- continue a paused countdown
    -- timer:stop()    -- stop and rewind
    -- timer:reset()   -- rewind without changing running/paused state
end
