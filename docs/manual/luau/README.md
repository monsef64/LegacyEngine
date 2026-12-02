# Native Luau manual verification

`walkthrough.cpp` is a manual executable source, not a test target. Link it
against the production `legacy_scripting` dependencies and generated engine
version header. Run from a scratch checkout directory: it writes
`.cache/luau-assets/Example.luau`. No automated test integration is provided.

Observed on the sandbox's native Linux build:
- Two ordinary global fields discovered; numeric override is 5.
- RigidBody Inspector reference resolves, and velocity.x becomes 1.
- Typed locals and interpolated strings compile and execute in native Luau.
- Event payload is `42 world`; level notification receives `Example`.
- Cooperative task resumes; update can access self and mouse delta.
- Destroy callback runs; serialization roundtrip yields two objects.

The editor and player translation units also pass C++17 syntax checks with
cached dependency headers. These checks do not prove production linking,
desktop input/rendering, API completeness, or MinGW-w64 compatibility.

Remaining manual checks: runaway-loop interruption/recovery, nested tasks,
all gameplay service families, editor Play rollback, screenshot/brightness,
standalone pacing, Code/Zed workflows, and full native platform builds.

## Precompiled SDK import

`prebuilt.cpp` is a standalone manual compiler/VM link walkthrough. Link it with
the imported `Luau.Compiler` and `Luau.VM` targets from `cmake/LuauPrebuilt.cmake`
and include the engine `src/` directory. A locally packaged GCC 12 SDK configured,
linked and executed `Prebuilt Luau: 42` without compiling upstream sources in the
consumer build. Public SDKs are built separately for the engine CI toolchains.
The package importer rejects platform/CRT, revision and GCC-major mismatches.

## Plain source and Inspector drops

The walkthrough now uses `speed = 3` and `body = self:getComponent(RigidBody)`,
with private locals, string content and a nested global assignment that must not
be exposed. It still discovers two fields, applies speed=5 before onStart, and
resolves the assigned body. Custom declaration keywords are rejected by the
unchanged native compiler. Shared asset slots and script string overrides now
accept validated ASSET_PATH drops; typed reference slots accept LEVEL_OBJECT
drops only when the object has the requested component.

Desktop follow-up: drag correct/incorrect asset types into script, texture, audio,
animation and model slots; drag scripts/assets onto exposed string textboxes;
reject directories/out-of-root paths; verify Undo/Redo, save/reopen and Play/Stop
rollback. Drag compatible/incompatible Hierarchy objects onto reference fields.
Graphical drag/drop behavior has not been exercised in this headless environment.

## Disk project reload regression

The native walkthrough also calls `ProjectIO::save` and `ProjectIO::load` on an
actual `.legacy` file with external `Settings/ProjectSettings.json`. Observed:
`Disk script/path/overrides/reference restored=1`. This checks the attached script
path, enabled flag, scalar override and remapped component reference after reload.
Previously the file loader called only the legacy decoder, silently losing
JSON-only LuauScript components despite their presence in the saved project.
The file loader now restores settings and uses the complete project decoder.

## Cross-object Script access

The native walkthrough creates the caller before the callee and resolves
`MyBoy_iirwue` during onStart. Observed:
`Cross-object mixed-case lookup/calls/privacy/stale handle=1`. It verifies missing
and wrong-case lookup return nil, optional `.luau` suffix, scalar field read/write,
colon-call argument handling and return value, local privacy, and a controlled
script error after destroying the target. No pcall API was enabled; stale-access
diagnostics are observed through the native logger. No automated tests added/run.

## Timer component

Native walkthrough output: `Timer script creation/control/events/disk settings=1`.
The script creates Timer through addComponent, configures duration/loop, starts and
pauses it, resumes onUpdate, receives a coalesced looping timeout, stops/rewinds and
restarts as a one-shot, and verifies stopped/remaining state on final expiry.
A real disk save/load restores settings with fresh countdown state. Timer definition
loading and native semantic analysis of CreateTimer.luau both reported zero script
diagnostics. Desktop Inspector controls, reorder/copy/reset and Play rollback still
require graphical verification. No automated tests or targets were added/run.

## Optional typed empty slots

Native walkthrough observed `Optional typed fields/discovery/nil/overrides/disk=1`.
It discovers eight slots (GameObject, RigidBody, Timer and five asset types), rejects
local/nested/unknown/nonoptional/scalar declarations, executes top-level nil defaults,
checks nil with no overrides and explicit cleared asset overrides, then binds assigned
component and asset paths before onStart after a real project disk save/load.

Native definition analysis of EmptyInspectorSlots.luau reported zero diagnostics
with exported asset path aliases. The companion scanner manually recognized simple
`nil :: Type?` defaults and ignored locals; complex union formatting remains native-
Inspector-authoritative. Native compilation and editor/player syntax checks passed.
Desktop filtered picker/drops, clear, Undo/Redo and Play rollback remain pending.
No automated tests or test targets were added/run.
