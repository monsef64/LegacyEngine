# Jolt runtime OOM recovery — maintained memory fork, revision 2

## Supported engine runtime contract

LegacyEngine uses a repository-maintained patch to pinned Jolt 5.3.0, not a
catch-and-continue wrapper around upstream `PhysicsSystem::Update`. The runtime
path is one rigid-body collision step per fixed tick, engine-owned shapes and
listeners, with native jobs joined before publication. The ordinary Physics
budget remains 32 MiB; allocation admission can refuse a scene rather than raise
that ceiling or silently omit a collider.

### Before native update

- `LegacyReserveJobs()` commits the job freelist's lazy pages.
- `PhysicsSystem::LegacyReserveUpdate()` commits native broadphase node pages and
  reusable node-ID/center buffers. A failed page admission retains only fully
  committed pages and does not consume freelist slots, so retry is safe.
- `LegacyGetUpdateScratchSize()` sums the aligned sizes of **every temporary
  request for one rigid-body step**: step context, in-flight pairs, active
  constraints, contact buffer, island links/indices/ends/sort/step counts, large
  island splitter masks/indices/splits, CCD bodies/map/sort. It includes all
  existing bodies, not just currently active bodies, because contacts can wake
  sleeping bodies. The sum deliberately does not subtract earlier frees.
- Physics admits this bound into `TempAllocatorImpl`, with **no malloc fallback**.
  It replaces the earlier guessed 16 MiB reservation. The arena is retained and
  reused; growth is admitted before native locks/jobs. A script can add bodies
  in `beforeStep`, so the bound is rechecked after script synchronization too.

A native allocation rejection here latches `Fault::ScratchMemory` or
`Fault::NativeAdmission`. No native update starts. Initial scratch admission is
before gameplay callbacks; a subsequent admission failure cannot roll back
scripts that already ran. On reset after failed scratch growth, the old arena is
released so retry does not require overlapping old/new arenas indefinitely.

### Inside native update

Job/node backing pages and tree buffers have already been admitted. Solver
scratch never calls the heap. Enhanced internal-edge collision collectors can
still grow their local arrays: the fork contains `bad_alloc` around collision
dispatch, flags `LegacyOutOfMemory`, wakes bodies referenced by partial completed
contacts, and returns through the **normal job dependency completion path**. It
does not unwind a worker job or leave its dependent jobs blocked.

Engine contact-added/persisted/removed callbacks are `noexcept`, catch allocation
failures and latch an atomic flag. They never reset native state, format logs or
publish gameplay events on a worker. Once Jolt returns and joins all jobs, the
owner rejects an incomplete contact/pose batch, clears public events and latches
a fault. Event-publication failure is also contained, including failure after
only one recipient has been appended.

No poses/velocities from the rejected native step are copied back into ECS.
Previously completed fixed steps, script side effects and earlier synchronization
changes are not rolled back. Completed native capacity errors also fault physics.

### Synchronization, reset and application behavior

Synchronization allocation failures now propagate to the owner fault boundary;
they no longer just mark one actor failed and continue gameplay with a missing
collider. Native node pages are admitted before inserting a body. The engine
records ownership of a newly created body **before** broadphase insertion can
allocate, and can release an owned body that has not yet been added.

A fault disables updates/queries until explicit owner-thread `reset()`;
occupancy queries fail closed. The editor pauses Play and the player exits its
gameplay loop through the normal error/shutdown path. Reset releases actors and
engine contact/pair data, clears time/fault, preserves the asset root/provider,
and reuses initialized native solver/job pools instead of constructing an
additional native world under memory pressure. Call it between updates, never
from a solver callback.

## Reproducible fork and SDK compatibility

- Patch: `patches/jolt/0001-update-admission.patch` (Jolt's MIT headers retained).
- Per-file pristine/patched SHA256 values: `patches/jolt/manifest.json`.
- Application: `python3 scripts/patch_jolt.py JOLT_SOURCE_DIRECTORY`.
- CMake applies it for fetched sources **and** offline source-directory overrides.
  Unknown/local source edits fail closed; reapplication and interrupted partial
  application are safe. No external `patch` executable or source Git checkout is
  needed. Source builds now require a Python 3 interpreter.
- Jolt is rebuilt with C++ exceptions enabled. This matters: allocation unwinding
  must run native RAII destructors in the contained dispatch/admission paths.
- SDK metadata must advertise `LEGACY_SDK_JOLT_MEMORY_REVISION=2`; old archives
  are rejected rather than silently losing the guarantee. Old immutable
  `dependencies-v3` SDKs need replacement builds; use source builds meanwhile.
  The SDK producer/importer now targets a new immutable `dependencies-v4` release;
  it has not been published by this change and its new digest manifest is empty.
  Do not reuse the old v3 digests for changed binaries.
  The new native methods also require matching archive symbols at link time.

## Validation

Configure `-DLEGACY_BUILD_CPU_VALIDATION=ON`, then build/run
`legacy_validate_physics_oom`; it also runs in `legacy_cpu_validation`. Only that
target defines `LEGACY_PHYSICS_FAULT_INJECTION`.

Historical validation of revision 1 (before the unvalidated revision-2
startup/cooking changes below): actual Jolt tests passed:

- rejection of **each of 88 native synchronization allocation requests**, with
  stopped APIs, reset/retry, and no retained tracked bytes/blocks after teardown;
- rejection of **each of 5 first-step native admission requests**, with the same
  retry/leak checks;
- a 200-body connected large island with CCD enabled, ten native steps with
  heap allocation forbidden, using the calculated scratch bound without overflow;
- 200 warmed steps with dirty/moving broadphase bodies while native allocation
  callbacks are armed to throw on any heap request: **zero native heap requests**;
- native collision-dispatch OOM after partial contacts, in both reduction modes,
  with a previously sleeping body: jobs join, scratch empties, and body removal/
  destruction proves native update locks were released;
- engine callback add/remove faults, partial event-publication rejection, stopped
  queries, no rejected-step ECS pose/velocity copy, reset with all native
  allocation callbacks throwing, successful resume, and 50 stable-usage cycles;
- the prior ray/event lifecycle test (20,000 closest/filtered queries).

The engine-side ASan/UBSan version passed. A second build additionally
instrumented all five modified native implementation files (PhysicsSystem,
BroadPhaseQuadTree, QuadTree, IslandBuilder and LargeIslandSplitter), plus the
inline admission code; all markers, including the 200-body CCD bound check,
passed. Other native dependency files used the ordinary release archive. UBSan
vptr checking was disabled to match Jolt's RTTI-disabled configuration.

The final serial editor/player build and aggregate CPU validation passed.
Windows GNU cross compilation also passed for the engine physics translation
unit and all five modified native implementation files, using strict C++17 and
exceptions enabled. This is not full native MinGW linking/execution or driver
validation. Fresh patch application, idempotent reapplication and modified-source
rejection were checked independently.

## Boundaries — not a universal exception-safe Jolt replacement

This contract covers the engine's runtime path, not arbitrary third-party Jolt
extensions. The scratch bound is for **one rigid-body collision step**; it rejects
soft-body worlds. Multiple collision substeps, custom native job systems, custom
step listeners/shape callbacks, debug renderer allocations and arbitrary user
exceptions need their own reviewed admission/cleanup contracts before adoption.
The engine does not expose those features through this native update path.

Factory/type registration, partial native world construction at startup and
model/mesh/cooker construction cleanup have additional revision-2 implementation
changes described below, but are not fault-swept by the historical runtime tests. A caller must not catch an arbitrary native
exception and resume a partially constructed world. The synchronization sweep
uses the ordinary box actor path, not every possible importer/hull/terrain input.
OS overcommit/OOM-killer termination cannot be recovered by C++ allocation catches.

Upstream Jolt still manually holds locks across its update and is not generally
exception-safe. Before the fork, a disposable child probe that denied its
14,155,776-byte scratch fallback allocation caught `bad_alloc`, then aborted on
reset with `std::system_error: Resource deadlock avoided`. The fork removes that
runtime fallback path rather than making arbitrary unwinding of `Update` safe.
No blanket catch around `Update()` or whole worker jobs is used.

Memory-accounting coverage remains paused. Whole-engine transition reservation,
zero-allocation audit, real GPU validation, native Windows execution and
representative gameplay RSS acceptance are separate remaining work.

## Revision 2 implementation follow-up — no tests/builds run

At the user's request this follow-up was implemented without running tests or
builds. Earlier passing results above apply to revision 1, not to these edits.

Changes:

- Worker startup catches failure after partial thread creation, stops/joins
  started workers, and frees admitted queue-head storage even if no thread made
  it into the vector. This prevents joinable-thread member destruction during
  constructor unwinding.
- Barrier initialization publishes its array count only after successful
  construction; debug teardown skips a null array.
- Broadphase layer teardown tolerates an uninitialized/rootless layer after
  partial native world initialization.
- Engine type-registration startup owns the factory until registration
  succeeds, clears partially published registration/default-material state on
  failure, and clears the global factory pointer before rethrowing.
- Mesh cooking uses a scope guard for its placement-constructed triangle
  splitter, including when AABB tree construction throws.
- Convex hull triangle construction temporarily owns each allocated edge until
  the ring is complete; new faces are freed if list insertion throws; planar
  face construction keeps a closed, destructible edge ring after each admitted
  edge rather than only after the entire loop succeeds.

The patch and per-file hashes include these source changes; the engine and SDK
now require memory revision 2. Clean upstream source is required when moving
from an older already-patched source directory: unknown/older patched files
remain rejected rather than overwritten. The SDK release has not been published.

### Completion of the engine-supported cleanup implementation

The follow-up source review and implementation also cover:

- **Hash-table growth:** restores the old allocation, control bytes, element
  count, capacity and load count if replacement storage admission fails. The old
  code unpublished those pointers before allocation and could orphan a table.
  This applies to the native registration/cooking maps. It does not add a
  generic strong guarantee for arbitrary throwing custom key/value moves.
- **Factory registration:** rolls back the just-published name/hash entries on
  allocation failure or unsuccessful base registration. Rollback erases by key,
  not by an iterator that recursive registration can invalidate. A failed hash
  insertion therefore cannot leave a name-only entry that a retry mistakes for
  a completed registration.
- **RTTI initialization review:** the engine configuration disables native object
  streaming. Native RTTI uses function-local statics and fixed-capacity base/
  attribute arrays; the C++ local-static initialization guard permits retry if
  construction throws. No separate heap-owning published RTTI singleton was
  introduced. Factory/default-material publication cleanup remains owner-owned.
- **Rigid body construction:** an unpublished body has a scope guard until shape,
  mass properties, layer and pose initialization complete. A failure in those
  steps releases the body rather than leaking an allocation with no body ID.
- **3D hull topology review:** face ownership remains in the builder, each
  partially constructed ring remains destructible, and face conflict-list
  capacity is now admitted before a merge transfers rings and deletes edges.
  A failed cook is discarded; partially updated hull builders are not resumed.
- **2D hull cooking:** initial edges are temporarily owned until their ring is
  complete. Replacement edges and their redistributed conflict lists are built
  before unlinking the old horizon. Only a nonallocating pointer/deletion phase
  commits the replacement, so OOM cannot strand detached old edges.
- **Mesh cooker review:** triangle splitters have scope ownership; AABB tree,
  codec output, triangle lists and cooked shape data use member/local owning
  containers. A failed cook destroys its temporary data instead of publishing a
  partially cooked collider.
- **Allocation-free broadphase destruction:** the dying nodes' parent fields are
  reused as an intrusive traversal work list after the old query tree has been
  discarded. The destructor no longer grows a local array on a deep tree while
  the heap is already exhausted. Destruction remains an owner-only operation
  after queries/jobs have stopped.

This completes the implementation pass for native startup/construction/cooking
cleanup in the engine-supported rigid-body configuration. Startup failure still
propagates out of construction; it does not create a usable faulted Physics
object. Cooking/synchronization failure latches the existing owner fault boundary
and requires reset/retry rather than continuing with a missing collider.

**No tests, builds, sanitizers or Windows compilation were run for revision 2, at
the user's request.** Completion here describes the source implementation and
review, not a validated universal exception-safety guarantee. Soft-body cooking,
custom native job/listener/shape extensions, object-stream serialization, debug
renderers and OS process termination remain outside this engine contract. The
updated dependency SDK still needs building/publishing.

### Scratch growth / silent Play pause follow-up (unbuilt, untested)

Scratch admission now releases an undersized temporary arena before allocating
its replacement, at the owner-thread boundary where no native step is running.
Previously both old and new arenas were charged concurrently; this could reject
a growing scene even when the replacement alone fit the Physics budget, latching
a fault and stopping simulation. Capacity now rounds up to MiB high-water marks
instead of reallocating for every small body-count change. Budget ceilings and
native scratch bounds remain enforced; there is still no heap fallback in Update.

The editor reports a latched physics fault when it pauses Play rather than
silently appearing frozen. Failed scratch admission also logs the requested
capacity. Stop/Play resets the owner after the reported resource issue is fixed.
No builds/tests or reproduction run were performed for this follow-up; it fixes
a source-identified failure mode, not a confirmed diagnosis of every frozen scene.

### Admission sizing and stage diagnostics (unbuilt, untested)

The rigid-body count ceiling stays 16,384. Default in-flight body pairs are now
16,384 and contact constraints 4,096 (previously 65,536 and 16,384). The fork's
scratch bound includes the configured maximum contact count, not just current
contacts; the larger defaults consumed scarce tracked budget even in a small
scene. These smaller pools reduce baseline/scratch demand without increasing
the 32 MiB physics or 96 MiB total ceilings. Dense scenes can hit the smaller
pair/contact ceilings and will stop safely rather than silently lose contacts.
This is a capacity tradeoff, not a guarantee that arbitrary scenes fit.

Admission faults now capture the actual stage (initial body/collider sync,
post-FixedUpdate sync, unsupported scratch configuration, job pages, broadphase
buffers, or contained native-update allocation failure), plus current/limit
bytes for Physics and total tracked memory. Diagnostics use fixed storage so
failure reporting does not itself require a heap allocation. Snapshots are
after stack unwinding, so they need not equal the instantaneous failed peak.
No reproduction, build or tests were run. The prior generic admission dialog
alone cannot establish which stage or budget caused a user's failure.

### Superseding change: physics is no longer budget enforced

The user selected removal of physics usage budgets. Jolt now installs its normal
system allocator at startup; the physics maps/sets also use standard allocation.
Neither contributes to engine tag/total-budget enforcement. Earlier descriptions
of custom tracked Jolt callbacks and the 32 MiB physics ceiling are historical,
not current behavior. The proposed smaller pair/contact defaults above were
reverted: capacities remain 16,384 bodies / 65,536 pairs / 16,384 contacts.

Pre-step reservations, bounded scratch, fork cleanup and latched-fault safety
remain. They no longer reject allocations due to engine budget ceilings, but
system-memory exhaustion and native capacity limits can still fail. Exact-stage
fault diagnostics remain and no longer report misleading physics-budget usage.
Changing native allocator callbacks while a world is alive is unsupported; the
new allocator is installed only during runtime initialization. No tests/builds
were run. This is not a guarantee of native OOM recovery or bounded process RAM.
