# Scripting services and scope

[Gameplay services](gameplay-scripting.md) now include bounded persistent SaveData,
native contact/mouse/playback callbacks, tasks/waits, named event subscriptions,
scene/prefab operations, physics queries, typed Inspector overrides, cross-script
calls and deferred level requests.

Gameplay UI, runtime eval and pre-quit hooks remain absent. The native integrated
code editor is available for authoring only, not as a script API. Native window-close behavior and project VSync remain independent
of scripts. The Console is diagnostics-only; it cannot execute source strings.
Resolution/screenshot script bindings are not provided.
