-- Attach to an object with a Collider for collision callbacks.
global number speed = 3

function onStart()
    on("RoundStarted", function(round)
        print(`Round {round}`)
        Game.saveInt("round", round)
    end)
    task(function()
        waitForSeconds(1)
        emit("RoundStarted", Game.loadInt("round", 0) + 1)
    end)
end

function onCollisionEnter(other)
    print("Contact received")
end

function onMouseDown()
    print(self:getName())
end
