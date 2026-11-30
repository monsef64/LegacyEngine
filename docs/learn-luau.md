# Learn Luau

Start with a `.luau` asset created in the Asset Browser and attach it using
**Luau Script**. The engine also accepts `.lua` and `.ls` assets.

## Values, functions and vectors

```lua
speed = 30
local elapsed: number = 0

function onStart()
    print(`Started {self:getName()}`)
end

function onUpdate(dt)
    elapsed += dt
    self:translate(speed * dt, 0, 0)
end
```

Ordinary top-level global assignments expose supported Inspector values; local
variables remain private. No custom syntax is used. Source initializes normally,
then explicit Inspector overrides apply before onStart. Numbers, strings, booleans,
nil and tables are normal Luau values. Use `:` for methods and `.` for properties.

## Components

```lua
function onStart()
    local body = self:getComponent(RigidBody)
    if body then
        body:setVelocity(Vector3(0, 2, 0))
    end
end
```

Lookup does not add a component. Vector property getters return copies; write
back the complete value after editing. Changes during Play follow the editor's
Play/Stop rollback rather than becoming authored edits automatically.

## Tasks and events

```lua
function onStart()
    on("RoundStarted", function(round)
        print(`Round {round}`)
    end)
    task(function()
        waitForSeconds(1)
        emit("RoundStarted", 1)
    end)
end
```

Waits suspend the current callback/task. Never busy-loop while waiting for time.
Use `onUpdate(dt)` for frame work and `onFixedUpdate(dt)` for fixed-step work.
Use `onDestroy()` for non-yielding cleanup.

Continue with the [workflow](scripting.md), [full reference](scripting-reference.md),
[components](components-scripting.md) and [services](gameplay-scripting.md).
