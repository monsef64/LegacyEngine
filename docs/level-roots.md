# World / level-root arenas

## Actual ECS backing ownership

Every World now owns a LowMemory::LevelRoot. Its component pools allocate their
64-slot component pages from this root, rather than from separate tracked heap
blocks. This applies to decoded levels, editor Worlds, Play checkpoints and Undo
Worlds, not just the standalone LevelMemory demonstration primitive.

The root is a **segmented linear arena**: 256 KiB backing blocks allocated lazily,
up to 96 blocks, with oversized pages getting a larger block. World(rootLimit)
configures its byte cap (default 24 MiB). The global tracked Level-tag and aggregate
budgets still apply and may reject an allocation earlier; the default Level-tag
limit is 20 MiB shared across all live roots. Limits do not reserve memory eagerly.
Failed admission throws bad_alloc without falling back to untracked allocation.

Component pages, entity occupancy/generation/free-slot arrays, sparse/dense pool
indices and root control storage are charged to Level. Metadata vector growth uses
a stateful root allocator: copy assignment retains the destination root, while
move assignment transfers the allocation domain. Page pointer tables and pool/type
metadata retain their existing Entities accounting. Pages are not charged to both tags. Standalone PagedStorage
without an explicit root retains its previous separately owned allocation path.

Pages are stable and cannot be individually returned to the root. Destroying a
component runs its destructor, but its page space remains reusable by that pool
until root destruction. Repeated component-type/pool replacement can leave arena
space unavailable until unload; this is deliberate linear-root behavior, not a
compacting allocator. Reserve existing storage before gameplay to avoid growth.

## Destruction and transfer

PagedStorage retains its root and destroys all constructed components before
releasing its root reference. That runs strings, containers, shared CPU revisions
and ResourceLease destructors before the arena backing can disappear. It never
calls individual heap free on an arena-backed page. Explicit page cleanup remains
in place for standalone heap-backed storage.

World::adopt consumes a staged World's pools and transfers its arena root without
copying component pages. The editor and player level-poll publication paths now
both use adoption, as do entering/exiting a privately loaded prefab scene. These
staged Worlds are consumed only after the loading gate has returned them; camera,
source and preloaded audio/animation fields remain available on the transition.
Reusable Undo baselines still use restore rather than consuming their source. Old target components are destroyed first. The consumed
World holds the old, now-empty target root until it is destroyed or reset; normal
transition staging releases it at scope exit. References into the old target are
invalid. Existing serialized entity/generation restoration semantics are unchanged.

World::unload replaces the World with an empty root and frees the old pools/root
at the operation's scope exit. Ordinary World destruction and level adoption also
release their old roots. Individual entity destruction does not unload a level.
GPU deletion remains deferred/context-affine according to the asset-ownership
policy; releasing CPU level blocks is not a forced global cache purge.

## Snapshots and Play rollback

Full and sparse snapshots allocate **independent roots**. They never borrow the
live World's page backing. Shared immutable asset revisions and runtime resource
leases retain their existing ownership semantics; mutable nested data follows its
existing component copy semantics (this change does not deep-copy shared terrain).
Sparse delta application allocates missing destination pools against the live
destination root, not the checkpoint root.

World::restore first clones components and metadata into a staged independent
World. It adopts only after all copies/reservations succeed. A throwing component
copy or allocation failure leaves the target World intact; staged destructors
release partially copied components/pages.

PlayMode::play saves an independent World checkpoint. Stop consumes that saved
World with adopt instead of restoring by copying it again. The original entity
IDs/settings return, live runtime component owners are released, and the old
runtime root disappears when the consumed checkpoint is destroyed. Stop therefore
does not require a third full ECS component-page allocation. Starting Play can
still fail if the live scene plus checkpoint exceed tracked budgets; failure does
not change Play state or discard the edit World.

## Loading samples and diagnostics

LevelSystem samples world.levelLoaded() after decoding, prefab/terrain validation,
dependency preparation and existing pool/headroom reservation. The root records
used bytes at the loaded point and its reservation peak at that point. Reservations
are monotonic within a root; current reserved bytes also describe its current
lifetime reservation peak. Restore samples the newly built checkpoint root too.

The editor low-memory panel displays the actual active World's root used/reserved/
cap and loaded samples. It also displays allocation-free atomic aggregate
root count, backing-reservation total and lifetime backing peak across live Worlds
and checkpoints, including worker-built roots. This captures overlapping ECS
root reservations, not all transition memory. Counters sampled concurrently are
approximate snapshots, not a transactionally consistent multi-counter report. The older LevelMemory diagnostic registry remains for
standalone primitive consumers; it is not the source of these World counters.

**These samples are not whole-level load peaks or process RSS.** JSON decode staging, general component strings/vectors, particle SoA, physics/
audio allocations, shared cached resources and driver storage retain separate
ownership/accounting. Terrain payload arrays and script-field map nodes now use
tracked Level allocations; Lua VM allocator blocks use Scripts accounting, as
described below. A complete all-payload level
arena migration and whole-transition CPU/GPU/RSS peak accounting remain open work.

## Manual verification

The manually invoked level-root ASan/UBSan exercise passed:

- Actual ECS component pages reserve arena backing.
- Snapshots have independent roots and component addresses.
- A throwing snapshot component copy leaves the destination World unchanged.
- 100 Play edit/Stop cycles return to the same tracked baseline.
- Staged adoption transfers the root identity; explicit unload frees its pages.
- Root-cap exhaustion rejects growth without a fallback allocation.
- All constructed component destructors run and tracked memory returns to baseline.

The existing resource-lease manual was rebuilt with the new World layout and
passed snapshot/worker/teardown lifetime checks. Broad renderer/editor/player/
level integration syntax checks pass. No automated test targets were added or
run. Full runtime level-transition, script/physics rollback and GPU validation
remain unverified.


## Nested payload follow-up

Terrain's shared Data/control allocation, height and weight arrays, grass/tree
instances/prototype vectors, revision arrays and cached bounds now use tracked
Level allocations. Terrain editor, loader, bake and asset-browser copy-on-write
creation paths use the same tracked Data factory. Serialized values/formats remain
unchanged. Large mutable terrain vectors deliberately remain independently
reclaimable allocations, not monotonic page-root allocations: repeated sculpting,
resizing and shared snapshots would otherwise strand obsolete backing until root
unload. The last shared Data owner releases its payload; unloading one World must
not free terrain still owned by a checkpoint. Nested std::string buffers inside
these structures remain outside exact allocator tracking.

LuauScript field-map node allocations now use Level tracking. Key/value strings
and other standard component containers still retain their original allocations.

Lua VM C allocator blocks now use a dedicated `scripts` budget (default 32 MiB,
subject to the existing 96 MiB aggregate and per-VM limit). These are VM-owned,
not ECS arena pointers; lua_close/reset releases their accounting through the
allocator callback. C realloc admission reserves the entire new block before
reallocating, then releases the old reservation after success. On failure it
preserves the original pointer/accounting. This conservatively requires old+new
budget headroom for a resize. VM initialization/runtime OOM handling and native
binding allocations are not established by allocator-helper verification.

The expanded manual sanitizer exercise passed tracked shared terrain survival
across unload/checkpoint destruction, independent terrain copy data, allocator
resize/rejection/free accounting, and clean tracking/block counts. Broad syntax
checks cover the changed terrain/editor/VM paths. This does not establish full
Jolt, Lua runtime execution or GPU/level integration correctness.

**Complete level-memory coverage remains unfinished:** general component string
buffers, several nested standard containers, third-party physics/job allocations,
VM native binding allocations, audio/mix temporaries, JSON/import staging and
whole-transition process peaks still need explicit migration or instrumentation.
Do not count container object/page bytes as their missing heap payloads.

## Physics allocator follow-up

The Physics tag (default 32 MiB, subject to the aggregate tracked limit) now covers
Jolt normal/aligned allocation callbacks, reallocation and free, plus native
body/contact-pair/contact-removal map/set nodes. Jolt's callbacks install once,
before factory/type registration and the first Physics scratch/job/system objects.
They remain installed through runtime teardown: callbacks are process-wide and
must not be swapped per level while jobs or shared shapes may still own blocks.

Jolt objects do **not** borrow World arena pages. The owning physics subsystem,
shape/type registries and jobs control their lifetimes. Physics reset/destruction
retains its existing destruction order; a level unload does not independently
free pointers still used by the physics subsystem. The existing 1 MiB Jolt temp
arena and its malloc fallback now both go through these callbacks.

Self-describing aligned allocation blocks store backing size, requested size,
alignment and tag. Accounting includes header/alignment allowance. Reallocation
allocates replacement storage before copying/freeing the original, so failed
admission preserves the old data. Its old+new reservation peak is real concurrent
backing in this implementation. Allocator-family mixing and replacing callbacks
after allocation are forbidden. Budget operations are synchronized for job-thread
allocation/free; successful allocation metadata operations do not grow a map.

A Jolt build with JPH_DISABLE_CUSTOM_ALLOCATOR cannot use callbacks. That build
retains Jolt's default allocator; only the engine-side tracked containers remain
covered. Do not claim Jolt heap coverage for such a binary. Precompiled-library
configuration must match the headers' allocator ABI and be checked in the full
platform build.

The callbacks throw bad_alloc when an allocation cannot be admitted, rather than
returning a null pointer from Jolt's operator-new hook. **Budget exhaustion is not
proven recoverable during simulation/jobs**: third-party noexcept/thread boundaries
may terminate, and partial type registration is not transactional. Configure
adequate physics headroom; graceful OOM recovery requires a separate audit. Reset
also constructs its replacement before destroying the old simulation, so both
instances can overlap in the tracked peak.

Manual ASan/UBSan verification compiled real Jolt Memory/IssueReporting sources and
exercised its TempAllocatorImplWithMallocFallback, 1,000 normal realloc/free cycles,
alignments through 256 bytes, overflow/admission rejection preserving old data,
worker-thread freeing and clean tracking/block counts. The actual physics.cpp and
luau_vm.cpp translation units passed independent syntax checks in addition to the
broad integration pass. This is not a full Jolt simulation/reset/job-system run.

The earlier blanket "third-party physics allocations untracked" boundary is now
narrower: custom-allocator-enabled Jolt blocks and listed native node containers
are covered. General component strings, other native containers/binding allocations,
import/audio staging and whole-transition RSS remain unfinished.

## Persistent model/animation payload follow-up

RuntimeModel part-name, LOD-descriptor and bone-offset arrays now use tracked
Meshes allocations. SkeletonPose parent/bind/matrix/residual arrays, nested
animation channel arrays and position/rotation/scale key arrays use the same
tracked allocator. Production skeleton construction uses a tracked allocate_shared
factory, covering its object/control allocation as well as nested array backing.
AnimationClip track and property-key arrays also use Meshes accounting; animation
editor copied-key storage uses that matching array type. The existing 16 MiB
Meshes ceiling and aggregate limit apply: larger CPU asset working sets may need
explicit budget changes rather than an untracked fallback.

These allocations are asset-owned, not borrowed World arena memory or temporary
staging. Immutable/shared revisions can outlive level unload. A weak skeleton-cache
entry can retain the allocate_shared block after the final strong owner releases
its arrays; the remaining block stays counted until the weak owner disappears.
Copying a clip copies its property track/key arrays and incurs their real backing
cost, while skeleton data remains shared. Logical ResourceBudget estimates remain
separate from allocator charges and must not be added to tracked totals or RSS.

Validated array sizes are reserved before publication/decoding loops to avoid
repeated growth peaks. Skeleton construction still briefly uses the original
modelLocalTRS return vector when building bind data; its temporary scope ends
before later channel/key decoding. That temporary is not falsely claimed to be
tracked by this migration. Failed tracked vector reserve retains the existing
vector's storage/data according to the normal container guarantee.

Serialization values, animation names and original assets are unchanged. The C++
array allocator types have changed: external C++ integrations with hard-coded
std::vector field types should use iterators or ModelOwnedArray. Script and on-disk
interfaces are unchanged.

The expanded ASan/UBSan manual passed real tracked skeleton construction,
shared/weak owner destruction, populated track/key array accounting, rejected
array growth preserving old data, 1,000 allocation-free memory reports and clean
tracked bytes/block counts. Broad integration syntax passed, as did explicit
physics and VM source syntax after the model-array migration. Full animation/
render/export runtime validation is still not established.

Remaining model/animation coverage includes nested string buffers, decoded upload
geometry/skin streams, evaluated pose/command/capture temporaries and parser/native
workspace. This migration closes persistent array accounting, not complete
model/animation staging or all steady-state allocation work.

## CPU geometry and skin-upload backing follow-up

MeshData vertex backing now uses the tracked Meshes allocator. This includes
worker-decoded mesh values and ordinary generated/explicit CPU mesh values; it is
not silently classified as temporary just because some instances are uploaded.
Their vectors own their backing until clear/destruction; move transfers the
allocation, copy creates separately counted backing. Renderer completion already
returns its unneeded decoded vertex backing after successful upload.

IndexedGeometry result vertices/indices and the deduplication hash's nodes/buckets
now use Meshes accounting too. Thus the source, indexing scratch and final CPU
upload arrays can all be reflected in a real overlapping allocation peak, rather
than accounting for only the eventual resident cache estimate.

GpuSkinning::PreparedSource vertex/range/influence arrays use the same tracked
allocator. A validation/counting pass checks influence arrays, bone references,
finite/nonnegative values and the existing 128 MiB influence bound before creating
the arrays. It counts positive-weight pairs plus the existing unweighted fallback,
then reserves once rather than repeatedly growing influences. Pending worker
results and prepared GPU-source caches retain their actual CPU backing until
publication/cancellation/upload cleanup erases them. This change does not borrow
World arena pages or alter the GL thread/lifetime policy.

These buffers share the existing default 16 MiB Meshes ceiling with persistent
model/animation arrays and the overall 96 MiB limit. Large imports and overlap
between source/index/skin buffers can now fail early at that ceiling. Configure
sufficient explicit headroom or use smaller assets; no untracked fallback is
provided. Allocation failure is not a new guarantee of automatic core-tag-pressure
LRU recovery. Resident-budget eviction and allocator-tag admission remain separate
mechanisms; graceful recovery/retry under every native caller is unfinished.

The manual mesh-memory ASan/UBSan exercise passed source/index/hash cleanup,
copy/move ownership, failed growth preserving existing geometry, skin-stream
prevalidation/reservation, 1,000 retained pending-payload reads and clean tracked
bytes/block counts. Broad integration and explicit physics/VM source syntax checks
passed. This manual does not perform GL upload or real physics collider creation.

Remaining geometry-related gaps include importer/parser/codec workspace, metadata
strings/maps, other authoring/terrain/environment scratch containers, evaluated
poses/palettes and end-to-end peak/pressure behavior. C++ integrations with explicit
std::vector<Vertex> field assumptions must use MeshOwnedArray or iterator copying;
on-disk formats and script interfaces are unchanged.
