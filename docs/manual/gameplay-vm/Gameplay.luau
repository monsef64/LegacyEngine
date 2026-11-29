global number speed = 2
local queried = false
function onStart()
    print(`field={speed}`)
    on("ping", function() print("ping") end)
    task(function()
        waitForSeconds(0.03)
        print("resumed")
        emit("ping")
    end)
end
function onUpdate(dt)
    if queried then return end
    queried = true
    local created = createGameObject("Spawned")
    print(findGameObjectByName("Spawned") ~= nil)
    destroy(created, 0.02)
    Game.saveInt("score", 42)
    print(Game.loadInt("score", 0))
end
function onCollisionEnter(other) print("collision") end
function onTriggerExit(other) print("trigger-exit") end
function onMouseEnter() print("mouse-enter") end
function onMouseDown() print("mouse-down") end
function onMouseExit() print("mouse-exit") end
function onAudioStarted() print("audio-started") end
function onDestroy() print("destroy") end
