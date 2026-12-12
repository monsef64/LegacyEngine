# Manual verification: Luau integration

## Build, authoring and persistence

- Build the pinned native Luau VM/compiler, editor, player and LegacyScriptCheck.
- Create `.luau` scripts; open `.luau`, `.lua`, `.ls` in the integrated editor.
- Verify Code and Zed opening with their commands installed.
- Attach one script per owner; check Inspector values and component references.
- Save/reopen, duplicate and undo/redo; verify Play/Stop rollback.
- Export a saved scene and inspect its script dependency closure.

## Runtime and safety

- Run `data/examples/luau/Spin.luau` on two owners; globals must be isolated.
- Check `onStart`, `onUpdate`, `onFixedUpdate`, `onDestroy` and native notifications.
- Verify focused named input and raw key/mouse/gamepad queries.
- Check `task`, time waits and audio/animation event waits; stopping cancels tasks.
- Submit invalid syntax and a runaway loop; inspect diagnostics and verify another
  valid script can keep updating. Check nested-task recovery separately.
- Try source over 64 KiB and more than 128 scripts; inspect diagnostics.
- Check asset-backed Canvas UI separately; it does not add runtime string evaluation or pre-quit hooks.

## Player and graphics

- Export `.luau`, `.lua`, `.ls` sources used by the level; run from a clean folder.
- Check level changes, startup, shutdown, screenshots, brightness and frame pacing.
- Verify Linux desktop/OpenGL and MinGW-w64 builds separately.

## Observed results

See [native walkthrough](luau/README.md). Only the results explicitly recorded
there are verified. Full service parity, runaway-loop recovery, desktop rendering
and Windows validation remain pending. No automated tests are part of this work.
