-- Attach to another GameObject. Inspect fields, enable the target override,
-- then drag the object with MyBoy_iirwue.luau into that GameObject slot.
target = nil
local otherScript

function onStart()
    if target then
        otherScript = target:getScript("MyBoy_iirwue")
    end
    if otherScript then
        print("Health before: " .. otherScript.health)
        print("Health after: " .. otherScript:takeDamage(10))
    end
end

-- Cached handles must not be accessed after their target is destroyed/disabled.
-- For long-lived interactions, resolve again from a still-valid target object
-- when needed, rather than assuming the cached script will always be available.
