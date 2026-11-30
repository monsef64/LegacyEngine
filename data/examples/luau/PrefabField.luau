-- Inspect script fields, enable the prefabToSpawn override, then drag a .prefab
-- from Assets onto that string field (or choose it in the asset picker).
-- Prefab is an ordinary runtime API returning a checked path string.
prefabToSpawn = Prefab("")

function onStart()
    if prefabToSpawn ~= "" then
        local instance = spawn(prefabToSpawn, Vector3(0, 0, 0), Vector3(0, 0, 0))
        print(instance:getName())
    end
end
