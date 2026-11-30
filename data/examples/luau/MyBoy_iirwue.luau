-- Attach this Script to the target GameObject.
health = 100
local minimumHealth = 0

-- Public globals/functions are accessible through getScript.
-- Locals such as minimumHealth stay private.
function takeDamage(amount)
    health = math.max(minimumHealth, health - amount)
    return health
end
