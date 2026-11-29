# Manual verification: component scripting

No automated project tests were added/run. Preserve manual examples for regression
walkthroughs when changing bindings, serialization, editor or runtime lifetimes.

## Native build and API inventory

- Build legacy_scripting and LegacyScriptCheck with the pinned AngelScript SDK.
  The scripting library now links legacy_json for native Animator asset preparation.
- Compile Spin.as and CharacterFPS.as through LegacyScriptCheck. Compile declarations
  using all typed component output lookups/properties and commands; no false editor APIs.
- Regenerate bindings, docs and both editor catalogs with
  `python3 tools/generate_component_bindings.py`; repeating must not duplicate methods.
- Inspect the generated component catalog for the 33 Inspector component types.
  Internal/editor metadata is not automatically reflected or made writable.

## Lifetime and native commands

- Create owners with existing components; obtain handles during Awake. Missing
  components return null. getOwner returns the original entity, never a reused slot.
- Retain handles while growing component pools, removing components, re-adding
  replacements and destroying/reusing owner slots. Re-resolve on each property call;
  isValid is false while absent/dead, true for a re-added type on the same live owner.
- Check property copies, readonly runtime state and float/vector finite/range checks.
  Cross-field failures restore the old value; invalid paths reject before mutation.
- Validate force/impulse accumulation, native audio/animation/particle/recoil command
  queues, typed Animator parameters, navigation requests, hierarchy and target references.
- Destroy/failure/disabling an owning script clears its controller movement requests.
  Script handles/VM globals never enter serialized scene data.
- Check static light property edits detach bake/mesh atlases; material color/specular
  edits set per-instance overrides and material assignment clears them.

## FPS character in Play

- Follow first-person.md: upright capsule, positive dynamic mass/gravity, controller,
  child active Camera/FPSCamera at eye height. Assign actions and CharacterFPS.as.
- Click focused Game to capture; Escape releases. Check pause/focus loss/Stop release.
- Walk into a solid wall, fall under gravity, jump only when grounded, sprint and stop.
  Confirm direction is local to character yaw, diagonal speed is normalized and dt
  is not multiplied into unit intent. Camera pitch must not tip the capsule.
- Verify multiple fixed steps, input edges, inactive hierarchy and disabled script.
- Save/reopen/duplicate/undo, then Play/Stop: authored components and script paths
  persist, while runtime commands and edits roll back with the existing world snapshot.

## Verification performed in the coding environment

- Built/linked the native runtime, compiler checker, JSON and SDK dependencies.
- Manually executed a VM walkthrough for all 33 types and 390 properties, including
  native controller intent/sprint/jump flags, body impulse, audio play, particle emit,
  recoil and navigation requests. These inspect native command state, not a full
  running physics/audio/render loop.
- Manually retained handles across pool growth/removal/re-addition and entity reuse;
  verified missing/dead owners and negative-speed rejection with the old value intact.
- Manually prepared the bundled Animator controller through script setters, queued
  native Play and confirmed Bool/Int/Float parameters and timer-driven Speed updates.
- Compiled the corrected FPS/Animator/Recoil scripts with the actual compiler; editor JavaScript syntax,
  VSIX packaging and the offline documentation build checked separately.
- Desktop FPS feel/collision behavior, full editor/player linkage, Windows/graphical
  execution and the rebuilt Zed WASM adapter remain unverified locally.

## Output-handle lookup

- Declare `CharacterController@ controller;` and call `self.GetComponent(@controller)`.
  Verify true/existing and false/null for all 33 overloads; wrong output types fail compilation.
- Repeat into a nonnull handle, then request from another owner missing that component:
  the previous handle must be replaced with null, without leaking or double-releasing.
- Verified manually in the VM: found=true, reassign=true, missing=false/null=true,
  replace-with-missing=false/null=true; native speed/movement commands still applied.
- The former per-type getters are removed, not aliases. Update existing script calls
  to GetComponent output syntax; C++ template-function syntax remains unsupported.

## Gameplay services: manual walkthrough

- Compile `GameplayServices.as` with the real checker. Attach to a collider owner,
  use an active Camera, and check solid/trigger Enter/Stay/Exit and left-button
  MouseEnter/Over/Exit/Down/Up on the Game image (also detached Game and locked input).
- Play/pause/resume/finish/stop AudioSource and Animation; verify callback names
  without `on`, no stale replay after inactivity, and safe component replacement.
- Scene create/find/clone/prefab: grow pools during Awake/Update, verify next-sync
  initialization, cloned hierarchy/native target remaps, and no copied VM state.
  Destroy a subtree from a callback; check one Destroy per module, no later Update,
  delayed deletion freezes while paused, retained owner/hit handles become invalid.
- Query rays/spheres/overlaps/boxes against actual Jolt colliders. Check layer mask,
  trigger exclusion, ignored owner, misses replacing nonnull hit handles, result
  array lifetime, finite/range validation and the documented result caps.
- Wait inside Start, then resume after several Updates; check a second script still
  updates. Schedule/cancel delayed callbacks, wait zero/repeatedly, destroy/disable
  waiting owners, Stop while suspended, and verify contexts release without resuming.
  Emit events from listeners; check next-Update delivery, unsubscribe and inactivity.
- Inspect script fields, add each supported override, save/reopen/duplicate/prefab,
  undo/redo and Play/Stop. Source defaults stay in force when overrides are removed.
  Renamed/removed/type-changed variables must not corrupt VM memory. Declaration
  discovery must never execute project global initializers in the editor.
- Cross-call a loaded attachment by name; check missing/inactive targets and invalid
  signatures, nested depth cap, suspended calls and failure isolation.
- Request levels during callbacks; verify publication outside execution, new module
  lifecycle, preload failures, busy/boundary rejection and Stop cleanup.
- Save/set/get/has/remove string data, restart exported game, and verify persistence
  outside temporary package mount. Check missing/corrupt files, per-game identities,
  write failure, Windows replacement/recovery, limits and deliberate Play persistence.
- Rebuild both editor packages/catalogs and check namespace completion/signatures.
  None of these steps should expose gameplay UI, eval or removed lifecycle hooks.

### Performed in this environment for gameplay services

- Built/linked the updated runtime/checker with real scriptarray and scriptstdstring.
- Manual VM walkthrough: Inspector float override applied before Awake (`field=9`),
  all five supported field types compile/reflection excludes consts, and project JSON
  override round-trip retained 9. Source global initializers were not run for discovery.
- Manual VM: Start suspended/resumed, delayed callback ran, queued event delivered,
  named call and a second attachment
  call/resume accepted, create/find worked and delayed deletion removed the temporary object/clone and left
  the two original owners. One Destroy notification appeared on Stop.
- Injected host-query result exercised single-hit handle, hit distance=5 and array
  length=1. Injected save adapter round-tripped `42`. Injected contact and mouse
  events reached their callbacks; native AudioSource.play emitted AudioStarted.
  These are VM/native command checks, not a live Jolt/render/audio or disk-save run.
- Linux syntax-only compilation passed for both app translation units (including
  Inspector and host adapters) using pinned SDL/ImGui/ImGuizmo headers and placeholder
  generated font/version declarations. This is **not** full editor/player linkage.
- Full graphical execution, actual Jolt queries/picking, prefab and level transitions,
  disk-save/Windows execution, and the Zed WASM rebuild remain unverified locally.

The console walkthrough sources are preserved in `docs/manual/gameplay-vm/`
(`walkthrough.cpp`, `Gameplay.as`, `Receiver.as`). They are intentionally not wired
into CMake/CTest or CI. To repeat manually, link the walkthrough against the built
scripting, AngelScript, JSON/compression libraries and run from the repository root.
It prints observations rather than making automated assertions.
