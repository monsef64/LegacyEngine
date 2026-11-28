# Manual verification: recoil, level preloading and animation waits

No automated tests should be added/run for this checklist. Verify on Linux
OpenGL and Windows MinGW-w64, both editor Play and exported player.

## Animation event tokens

- In lifecycle/task callbacks, play an assigned clip then wait(animation.onStarted),
  wait(animation.onFinished), wait(animation.onStopped), wait(animation.onRestarted),
  wait(animation.onPaused) and wait(animation.onResumed), using independent tasks
  where necessary. Tokens are next-occurrence events, not completed-state latches.
- Natural nonloop completion only emits Finished; looping emits Restarted rather
  than Finished. Replay emits Started and Restarted, new clip emits Started.
  Stop/Reset while active emits Stopped; no Finished for interruption.
- Test loaded and asynchronously loaded clips, zero-duration crossfades, invalid
  clips, deleted owners, removed/re-added Animation, inactive owners, runtime reset,
  project/level changes and Stop Play. Old tokens must not wake on replacement
  components. Existing onAnimation* callbacks and audio waits must continue working.
- Syntax/type/completion docs show the new tokens and Recoil properties/methods.
  Expose Recoil fields and verify component-reference injection/drag-drop.

## Current scripting scope

For current scripting checks, use [AngelScript verification](angelscript.md).
Only callbacks and bindings in the [API reference](../scripting-reference.md) are
supported; native editor/component checks here do not imply script bindings.
