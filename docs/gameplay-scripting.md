# Gameplay scripting services

These AngelScript APIs run in editor Play and the exported player. They extend the
[component API](components-scripting.md); they do **not** restore gameplay UI,
runtime eval, Lua, or pre-quit hooks. The native integrated editor is an authoring
feature, not a gameplay service. Built-in callbacks
have no `on` prefix. See `data/examples/angelscript/GameplayServices.as`.

## Native notifications

Optional global functions, all returning `void`:

- `CollisionEnter(GameObject@ other)`, `CollisionStay(GameObject@ other)`,
  `CollisionExit(GameObject@ other)` for solid physics contacts.
- `TriggerEnter(GameObject@ other)`, `TriggerStay(GameObject@ other)`,
  `TriggerExit(GameObject@ other)` for native trigger pairs.
- `MouseEnter()`, `MouseOver()`, `MouseExit()`, `MouseDown()`, `MouseUp()`.
  Picking uses the active Camera, its viewport, the displayed Game image and the
  nearest physics collider. Down/Up are left-button edges on the current hovered
  object, **not pointer capture**. Locked input picks the image center. Unfocused
  gameplay/Console input does not pick. Meshes without colliders are not pickable.
- `AudioStarted()`, `AudioFinished()`, `AudioPaused()`, `AudioResumed()`, `AudioStopped()`.
- `AnimationFinished()`, `AnimationRestarted()`, `AnimationStopped()`,
  `AnimationStarted()`, `AnimationPaused()`, `AnimationResumed()`.

Notifications go to the script on the receiving object (no parent bubbling).
Physics pairs are delivered after physics update; multiple fixed steps may occur
before that point. `other` may already be destroyed: check `isAlive()` before use.
Playback counters are sampled at script ticks, grouped by event kind, not a
sample-accurate ordered event stream. Inactive scripts consume playback counters
without replaying stale notifications. Up to 32 occurrences per kind per sample
and 4096 contact deliveries are accepted. Physics/picking see the last published
solver state, not immediately-created/moved colliders.

## Scene and hierarchy

```angelscript
GameObject@ item = Scene::create("Temporary"); // Transform + name only
GameObject@ found = Scene::find("Target");    // first exact name, or null
GameObject@ copy = item.clone();             // complete subtree/native components
bool parented = copy.setParent(self);        // null detaches, cycles rejected
GameObject@ spawned = Scene::spawnPrefab("Props/Crate.prefab", self.position, Vector3());
item.destroy(2.0f);                          // seconds; zero means deferred deletion
```

Prefab pose uses world position and Euler degrees. Asset paths must be project-relative.
Clone preserves authored script fields and remaps native hierarchy/target references;
it does not copy VM globals, tasks or subscriptions. Spawned/cloned attachments
Awake/Start on the next script synchronization, never recursively inside the factory.
Runtime-created objects can use authored prefab components or the typed
`object.AddComponent(@handle)` overloads. `object.RemoveComponent(handle)` removes
an existing component belonging to that object. Both share the scene-command
limit and are disabled during Stop. Adding an existing component preserves it;
new components use native defaults (configure required assets/dependencies).
`Scene::findByComponent("RigidBody")` returns matching objects.

Deletion is queued until callbacks finish; descendants and their modules are removed
together. Handles never keep a native owner alive. Objects queued for deletion stop
receiving later ordinary callbacks; retained handles can still report alive until
the safe deletion boundary. Destroy callbacks run before script-requested native
removal. Outside removals are detected on synchronization. Timers use playing
Update time, freeze while paused and clear on Stop. Scene creation/destruction,
cloning, parenting and level requests are disallowed during Stop. Limits: 128 scene
commands per script tick, 256 destruction timers, 10,000 scene objects.

## Physics queries

- `bool Physics::raycast(origin, direction, distance, RayHit@ &out hit, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)`
- `bool Physics::sphereCast(origin, direction, distance, radius, RayHit@ &out hit, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)`
- `array<RayHit@>@ Physics::raycastAll(origin, direction, distance, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)`
- `array<RayHit@>@ Physics::overlapSphere(origin, radius, uint mask = 0xffffffff, bool triggers = true, GameObject@ ignored = null)`
- `bool Physics::checkBox(center, size)` — axis-aligned, full edge lengths; native
  boolean query without layer/trigger filtering.

Vector arguments are `const Vector3 &in`. Directions are normalized by the binding;
zero/nonfinite directions and invalid distances/radii raise a script exception.
The mask selects native object layers. Missing single hits assign null and return
false. Result arrays are capped at 1024 native results. A `RayHit` has read-only
`point`, `normal`, `distance` and `GameObject@ getObject() const`; the latter returns
null if its entity generation has expired. Overlap hits use native overlap hit
semantics, not ray-surface intersections.

## Tasks, waits and named events

```angelscript
void Start() {
    Events::subscribe("Ready", "HandleReady");
    Tasks::wait(0.5f);                // resumes here on a later Update
    Events::emit("Ready");
    uint task = Tasks::after(1.0f, "Finish");
    // Tasks::cancel(task);
}
void HandleReady() { print("Ready"); }
void Finish() { print("Finished"); }
```

`Tasks::wait(float seconds)` suspends only the current callback, retaining its stack.
Zero waits until the next Update. Other callbacks keep running: do not start a new
waiting Update every frame unintentionally. `Tasks::after` returns a task ID;
`bool Tasks::cancel(uint id)` cancels a pending delayed call belonging to the caller.
Delayed callbacks are named `void Callback()` functions in that attachment.

`uint Events::subscribe(const string &in event, const string &in callback)` returns
an ID; `Events::unsubscribe(uint id)` removes the caller's subscription.
`Events::emit(const string &in event)` queues a named, payload-free notification for
Update dispatch. Listener-emitted events wait for a later Update, avoiding recursive
broadcast. Unsubscribing before delivery suppresses that listener. Inactive listeners
skip events (not replayed later). Events are scene-local and clear on Stop.

Tasks/waits use playing time, freeze on inactive owners, and are released on component
replacement, owner deletion or Stop. New waits/tasks/subscriptions are forbidden in
Destroy/global initializers. Limits: 128 delayed tasks, 128 suspended contexts, 256
subscriptions, 64 queued events, 128-byte event/callback names, delay at most one day.
Each resume has the normal execution watchdog. At most 512 callback executions are
accepted per script tick, with at most eight nested cross-script calls. This is not
a hard total frame-time or script-heap guarantee.

## Cross-script calls and Inspector fields

`bool object.call(const string &in callback)` calls a named `void Callback()` in that
object's already-loaded, active attachment. It returns false for unavailable/failed
scripts; invalid callback names/signatures raise an exception. No arbitrary source,
file loading or eval is involved. Calls can suspend through `Tasks::wait`; success
then means execution was accepted, not that its delayed continuation has completed.
Use named events for decoupled, payload-free broadcasts.

Editable, non-const, unnamespaced global `bool`, `int`, `float`, `string`, `Vector3`,
`GameObject@` and registered component handles can have authored overrides. In Inspector choose **Inspect script fields**,
then **Override name**, and edit its typed value. Discovery compiles declarations
only: it never executes project initializers in the editor. New overrides start at
zero/false/empty/null, not the source initializer. **Use source default** removes the
override. Other unsupported types/classes, handles to const and injected `self` are not exposed.
Reference overrides use an object picker and resolve the requested component before
Awake. Missing/deleted targets or missing components resolve to null. A selected
reference is stored by scene object index, not a native/VM pointer; copying forests
and spawning prefabs remap internal references. Cross-world external prefab
references clear; same-world duplication retains external references.

```angelscript
RigidBody@ body; // Inspect script fields > Override body > choose its owner
void Awake()
{
    // Do not overwrite an assigned Inspector reference unconditionally.
    if (body is null) self.GetComponent(@body);
}
```

Overrides apply after source initialization and self assignment but **before Awake**.
They are not a live binding to the VM: Inspector edits during Play affect a future
module load, not an already-running global. Rename/remove fields deliberately;
stale overrides are retained for undo but ignored by the runtime; type changes are
ignored with diagnostics. Up to 128 overrides are serialized with their types in
levels/prefabs, copied with objects and included in editor undo/Play rollback.
Legacy Lua fields are still discarded, never imported into these overrides.

## Levels

`string Levels::current()`, `bool Levels::busy()`,
`bool Levels::load(const string &in name)`, `bool Levels::next()` and
`bool Levels::previous()` use the native single-active-level system. Load/relative
requests return acceptance, not completion. Loading/preloading is staged; the host
publishes a prepared world outside script execution. Existing scripts Stop and the
new scene starts with fresh modules. Unknown names, boundaries or a busy transition
return false. Runtime level mutation does not edit the project manifest.

## Save data

`SaveData::set(const string &in key, const string &in value)` persists immediately.
`string SaveData::get(const string &in key, const string &in fallback = "")`,
`bool SaveData::has(const string &in key)` and `SaveData::remove(const string &in key)`
provide bounded, game-owned string records, separate from level serialization.
Values can contain a game-defined schema. No script-selected filesystem paths.

Storage is `LegacyEngine/game-<stable identity hash>/save.json` beneath
`LOCALAPPDATA` on Windows or `XDG_DATA_HOME`/`~/.local/share` on Linux. Editor identity
is the project folder name; exported identity is the exported game name. Matching
names share saves; renaming changes the save namespace. Export mounting's temporary
asset directory never becomes the save location. Play rollback does **not** roll
back saves. Writes use temporary-file publication (Windows backup recovery).
Limits: 1024 keys, 128-byte nonempty keys, 4096-byte string values, 1 MiB file.
I/O or malformed save-data errors become script exceptions; no silent overwrite of
corrupt data. These records are not encrypted, authenticated or cloud-synchronized.

## Export and verification

Literal asset paths in `.as` files participate in export dependency scanning. For
computed prefab/asset names, include their files/directories in ExportAssets settings.
Only documented gameplay services are bound; no gameplay UI, OS/process or arbitrary
filesystem API is provided. Project scripts remain trusted code.

See the [manual verification checklist](../docs/manual/component-scripting.md) for performed
VM checks and the remaining graphical/editor/player/Windows verification work.


## Lua-parity additions

See the [detailed inventory and remaining gaps](angelscript-parity-additions.md)
for raw input, quaternion rotation, random, camera/material/skybox helpers,
component mutation, query components and level notifications. This is an ongoing
port, not a declaration that every historical Lua service is implemented.
