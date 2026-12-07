-- LuaJIT: ordinary assignments with optional Inspector-only comment hints.
-- Click Override in Inspector, then drag an object/component or asset into the slot.
-- @export body RigidBody
body = nil
-- @export target GameObject
target = nil
-- @export bigNoAnim AnimationClip
bigNoAnim = nil
-- @export sound AudioClip
sound = nil
-- @export texture Texture
texture = nil
-- @export prefabToSpawn Prefab
prefabToSpawn = nil
-- @export otherAsset Asset
otherAsset = nil

-- Locals are private even with an Inspector hint.
local timer = nil

function onStart()
    if body then body:setVelocity(Vector3(1, 0, 0)) end
    if sound then print("Assigned audio: " .. sound) end
    if bigNoAnim then
        local animation = self:getComponent(Animation)
        if animation then animation:playClip(bigNoAnim) end
    end
    if prefabToSpawn then
        spawn(prefabToSpawn, Vector3(0, 0, 0), Vector3(0, 0, 0))
    end
end
