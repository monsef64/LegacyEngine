# Gameplay scripting services

Luau scripts run during editor Play and in the exported player. Screen-space
Canvas UI is authored with RML/RCSS assets. Arbitrary RML elements do not expose a
Luau event bridge; runtime source evaluation and pre-quit hooks remain excluded.
See the [Canvas UI guide](game-ui.md).

## Objects and components

Use `createGameObject(name)`, `findGameObjectByName(name)`, `self:getComponent(Type)`,
`self:addComponent(Type)` and `destroy(object, delay)`. Parenting uses
`setParent(child, parentOrNil)`. See [components](components-scripting.md).

## Events and tasks

```lua
function onStart()
    on("RoundStarted", function(round) print(round) end)
    task(function()
        waitForSeconds(1)
        emit("RoundStarted", 1)
    end)
end
```

`on` returns a listener token for `off(token)`. `emit` queues primitive payloads.
Tasks and callbacks are owned by the script and stop when it stops.

## Physics and notifications

Use the raycast and physics entries in the [reference](scripting-reference.md).
Callbacks use `onCollisionEnter`, `onCollisionStay`, `onCollisionExit` and their
`onTrigger…` equivalents. Other targeted callbacks include `onMouseDown`,
`onAudioStarted`, `onAnimationStart` and `onNavMeshAgentArrived`.
Do not assume a contact's other object remains alive after destruction.

## Levels and assets

`loadLevel`, `loadLevelAsync`, `unloadLevel`, `restartLevel`, `getCurrentLevel`,
`setCurrentLevel`, `nextLevel` and `previousLevel` provide level control.
`onLevelLoaded(name)` and `onLevelFailedToLoad(name, error)` report results.
Prefab and asset constructors and their exact signatures are in the reference.
Use explicit project-relative paths; computed paths require explicit export
inclusions when the exporter cannot discover them statically.

## Persistence and platform

`Game.saveString/Int/Float/Bool/Table/Vector3` and the matching `Game.load…`
functions provide per-game persistence. `File` offers sandboxed file operations
under `Game.userDataPath`. `Screen` exposes display settings and screenshots.
The embedded editor Game view shares the UI loop, so standalone frame pacing
cannot independently pace that view.

The [complete reference](scripting-reference.md) lists all current catalog
signatures. Full gameplay-service parity and platform verification are pending;
these guides do not claim every binding has been manually validated.
