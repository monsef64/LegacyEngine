# Scripting services and scope

[Gameplay services](gameplay-scripting.md) now include bounded persistent SaveData,
native contact/mouse/playback callbacks, tasks/waits, named event subscriptions,
scene/prefab operations, physics queries, typed Inspector overrides, cross-script
calls and deferred level requests.

Removed systems remain removed: no gameplay UI, runtime eval, internal code editor
or pre-quit hook. Native window-close behavior and project VSync remain independent
of scripts. The Console is diagnostics-only; it cannot execute source strings.
Resolution/screenshot script bindings are not provided.
