-- Standard Luau: ordinary global assignment plus a type assertion.
-- Click Override in Inspector, then drag an object/component or asset into the slot.
body = nil :: RigidBody?
target = nil :: GameObject?
bigNoAnim = nil :: AnimationClip?
sound = nil :: AudioClip?
texture = nil :: Texture?
prefabToSpawn = nil :: Prefab?
otherAsset = nil :: Asset?

-- Locals are private even when annotated.
local timer: Timer? = nil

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
