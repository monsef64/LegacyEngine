# Scripting services and scope

[Gameplay services](gameplay-scripting.md) now include per-game Game.save*/load* persistence,
native contact/mouse/playback callbacks, tasks/waits, named event subscriptions,
scene/prefab operations, physics queries, typed Inspector overrides, cross-script
calls and deferred level requests.

Gameplay UI is scene-persistent and emits queued Luau events; runtime eval and
pre-quit hooks remain absent. See the [UI Designer guide](game-ui.md). The native
integrated code editor is available for authoring only, not as a script API.
Native window-close behavior and project VSync remain independent of scripts. The
Console is diagnostics-only; it cannot execute source strings. `Screen` exposes
resolution and screenshot operations; `Game` exposes per-game persistence and
platform metadata. See the [full reference](scripting-reference.md). Full service
parity and desktop validation remain pending.
