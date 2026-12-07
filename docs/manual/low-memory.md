# Low-memory core: ownership, implementation and target measurement

## Scope and budget target

This is an additive C++17 low-memory core, compiled into editor and player. It is
not a completed conversion of the existing engine. Live ECS identity is now 32 bits (16-bit index/generation), with occupancy bits
and explicit generation retirement. Live component values now use reusable fixed
64-slot pages, with tracked 16-bit sparse/owner metadata and reserve/seal controls.
Material textures now transfer GPU ownership into the fixed-capacity handle cache,
while existing path lookup, streaming, preload pinning and the old GPU budget remain.
Main-renderer mesh VBO/EBO/VAO and lit/unlit program ownership now use strong
low-memory handles; the mesh metadata table is also tracked. Model-record/path
maps, audio caches, Jolt, Luau and most editor storage retain their legacy ownership.
Material property caching and other shader/resource systems are not all migrated.
LMPK remains a read-only package primitive, not the export manifest format.
Real exports now use authenticated LZ4 chunks and mapped encrypted input; the
reader still accepts older raw and Zstandard exports. Existing JSON/zlib/Zstandard projects remain readable and unchanged.

The default **96 MiB tracked CPU reservation cap** leaves theoretical headroom
within a 100–200 MiB process target. There is **no demonstrated 100–200 MiB process
RSS guarantee**. Driver allocations, mapped resident pages, heap overhead, stacks,
physics/audio/scripting and legacy systems lie outside that cap. The full editor
may need substantially more than a minimal standalone game. Run the measurement
checklist below before making a minimum-RAM claim. GPU storage is reported
separately; it is not counted as ordinary CPU RAM, though drivers/unified-memory
GPUs can retain significant CPU-side backing.

## Lifetimes and design

Caches/registries and each owning arena/pool are single-threaded. Budget accounting
uses a mutex so independent worker-owned particle buffers can allocate/free safely
while the main thread samples usage. Never concurrently access the same storage.
Configuration and logger changes are startup-only, before workers. Allocate backing
blocks at startup or explicit configuration/load operations, never in simulation. Arena/pool/cache failure is explicit
(null pointer/invalid handle/false); callers must provide degradation or abort
load. No implicit capacity growth or global-new interception is performed.

- `Budget` is the longest-lived owner. Fixed enum name tags give fixed-size
  current/peak/limit/block accounting without a dynamic dictionary. `allocate`
  and `deallocate` are tracked long-lived aligned heap wrappers; pair exact size,
  tag and alignment. Underlying allocator overhead is not tracked. Resource
  reservations are conservative ceilings, not claims of exact committed bytes.
- `Arena` owns one 64-byte-aligned backing allocation. Returned pointers are
  borrowed until `reset`, `release` or destruction. Any power-of-two requested
  alignment is honored if the block has space. Reset is O(1) normally; debug
  poisoning intentionally touches the used bytes. Release returns the block.
  No destructors run: use trivial scratch/SoA data or explicit cleanup.
- `Pool` owns fixed-stride payload and compact free-list metadata. Common objects
  make no per-object heap call. `ObjectPool<T>` constructs/destructs objects and
  destroys remaining live objects at shutdown. A T can still allocate internally;
  use allocation-free hot types. Failed constructors return their slot.
- `Handle` is exactly 32 bits: low 16 index, high 16 generation. Zero is invalid.
  Capacity max 65,536 slots **per owner**. On generation exhaustion a slot retires
  permanently (no stale-handle wraparound). Handles are scoped to a specific pool
  or cache: do not pass between owners or reuse after destroying an owner. Borrowed
  pointers from get() must not outlive that owning slot/reference.
- `nameId` is 32-bit FNV-1a. Release builds need no strings. `DebugNames` is a
  bounded 256-name debug-only table that detects collisions/full capacity and
  truncation attempts. It is opt-in at name registration, not a global name heap.
  Package producers must detect hash collisions; hashes are not collision-free.
- `ParticleSoA` demonstrates fixed arena-backed x/y/z/vx/vy/vz/life/color arrays
  and allocation-free swap-removal. It is not silently substituted into existing
  particle serialization or simulation. Dense indices are not durable handles.
- `ResourceCache` has one fixed slot table for all four resource kinds. `(kind,id)`
  shares the same handle and increments a refcount. `get` returns ready resources
  only. The caller owns one reference per successful request/retain and must
  release each. Zero-ref resources are queued for destruction; no hidden RAII
  refcounts or owning pointers. The cache must die **before** its GL context.
- `request` reserves persistent CPU bytes before queuing. Loaders may use the
  dedicated scratch arena, which resets before and after every callback: upload
  decoded vertices/pixels synchronously, release all scratch views before return,
  keep only backend GPU IDs/declared persistent payload. Scratch and persistent
  resource reservations must not count the same CPU bytes twice. GPU byte values
  are reported by the backend, not discovered via a driver query.
- `pump(N)` spends at most N load/destroy callbacks per call. Oldest-touched
  unreferenced entries are destroyed first, including partial cancelled loads.
  No referenced resource is evicted. If request can't fit or has no slot, it
  returns invalid; pump eviction then **retry request**. A failed load remains
  failed until all refs release and pump reclaims its slot. Failed payload cleanup
  is the destroy callback's responsibility. Pending loaders cooperate across
  frames using their payload; they must not retain scratch memory. One giant
  synchronous GL upload is not preemptible: split work inside the backend.
- `LevelMemory` owns a root arena and bounded list of retained resource handles.
  `hold` adds a new ref; caller still releases its original ref. `loaded()` records
  used bytes and lifetime arena high-water after load. `unload()` releases owned
  refs and frees the entire arena block; it is terminal, with GPU cleanup deferred
  to cache pump. Construct a new level owner for the next level. Pools/callbacks
  referencing arena storage must be destroyed before unload. Never manually reset
  or release the level arena: its handle-list storage shares that arena.
- `Package` owns read-only OS file mapping + OS handles (CreateFileMapping /
  mmap). A chunk view borrows mapping bytes. Never mutate/truncate a mapped
  package externally; this is an immutable local-asset reader, not a sandbox for
  hostile concurrent file modification. Mapping doesn't eagerly copy the file.
  Caller allocates bounded decompression output in scratch. Raw LZ4 blocks are
  bounds-checked by a small allocation-free decoder; frame containers/dictionaries
  are not supported. There is no compressor/package builder in this change.

### Startup configuration and diagnostics

`config/memory-budget.ini` is an optional **working-directory-relative** startup
file, read once by editor/player. Units are integer MiB, names are the budget tags
and `total`. Invalid/duplicate keys, zero/overflow sizes, trailing values and limits
below existing reservations reject the whole update. Missing file uses defaults.
The config is not automatically injected into old game export packages: deploy it
beside the working directory if overriding the defaults. This is separate from
the pre-existing ResourceBudget coordinator and does not change its legacy limits.

Profiler > **Low-memory core (adopted allocations only)** displays fixed-array
current/peak/limit/block rows, up to 16 live caches with resource counts/hit rates
and GPU bytes, and up to 16 level owner arena snapshots. Registry limits affect
only diagnostics, not object validity. No adopter means zero usage, **not** a claim
that the engine uses zero memory. Snapshot drawing avoids temporary vectors.

Use `-DLEGACY_MEMORY_DEBUG=ON` for allocation/free poisoning and tagged budget,
cache-reference and pool-object leak reports. Leak checking covers this core only;
it is not a global malloc/new leak detector. Typed ObjectPool cleanup intentionally
destroys surviving objects. Budget must outlive all clients for shutdown reports
to be meaningful. Default logs use fixed stack buffers and OS stderr writes; a
custom Logger must not allocate or reenter. Poisoning increases page residency and
should be disabled in release memory measurements. Debug name retention follows
`NDEBUG`, separately from the poisoning flag.

### Complete implementation files

Each system's complete declaration/implementation is in the following files:

| System | Header | Source |
|---|---|---|
| Tracking / budgets | `src/memory/budget.hpp` | `src/memory/budget.cpp` |
| Linear arena | `src/memory/arena.hpp` | `src/memory/arena.cpp` |
| Fixed pool | `src/memory/pool.hpp` | `src/memory/pool.cpp` |
| Live ECS component pages | `src/memory/paged_storage.hpp` | `src/memory/paged_storage.cpp` |
| Tracked STL adapter | `src/memory/tracked_allocator.hpp` | `src/memory/tracked_allocator.cpp` |
| Live particle SoA | `src/particles/particle_storage.hpp` | `src/particles/particle_storage.cpp` |
| Handles / IDs | `src/memory/handles.hpp` | `src/memory/handles.cpp` |
| Resource cache | `src/memory/resource_cache.hpp` | `src/memory/resource_cache.cpp` |
| GL buffer/VAO/program owner | `src/rendering/gl_object_cache.hpp` | `src/rendering/gl_object_cache.cpp` |
| Read-only mapping / LZ4 | `src/memory/package.hpp` | `src/memory/package.cpp` |
| Level lifetime | `src/memory/level_memory.hpp` | `src/memory/level_memory.cpp` |
| Hot SoA example | `src/memory/hot_data.hpp` | `src/memory/hot_data.cpp` |

UI: `src/editor/low_memory_panel.hpp`; config: `config/memory-budget.ini`.
No OpenGL versions/shaders or Y-up/right-handed conventions are changed. GPU
callbacks run against the engine's existing OpenGL3.3 context.

### Example adoption order

```cpp
LowMemory::Budget budget;
LowMemory::Arena scratch(budget, LowMemory::Tag::Frame, 1024 * 1024);
// Supply allocation-free callbacks for upload/destroy on the GL owner thread:
LowMemory::ResourceCache cache(budget, scratch, 1024, loadResource, destroyResource, backend);
{
    LowMemory::LevelMemory level(budget, cache, 16 * 1024 * 1024, 2048);
    auto h = cache.request({LowMemory::nameId("meshes/cube"),
                           LowMemory::ResourceKind::Mesh}, 0);
    if (h) { level.hold(h); cache.release(h); }
    // During frames: cache.pump(2); update SoA data; reset any separate frame arena;
    // After successful complete load: level.loaded();
} // releases level refs and root arena
cache.pump(1024); // bounded draining during explicit shutdown, context still current
```

Use a dedicated loader scratch arena: pump invalidates it. Do not pass the live
frame arena if frame-local data are still in use. The same declarations/ownership
order apply when using shared `coreBudget()` to populate the editor panel.

## Live engine adoption in this change

- `src/core/ecs.hpp`: Entity now occupies four bytes. Index 65535 is the invalid
  sentinel, so a World supports **65,535 slots total**, including retired ones.
  Creating beyond that limit throws a descriptive error, not silent truncation.
  Constructor inputs outside the representable range become invalid. The old
  `.index`/`.generation` API remains source-compatible. Rebuild all engine modules
  together: this changes the in-memory ABI, not the project JSON layout.
- Occupancy bits distinguish destroyed/retired slots from currently live entities.
  A forged/current-generation ID cannot refer to a freed slot. Snapshot, sparse
  delta and adopt/restore carry occupancy as well as allocator metadata.
- `tryGet`/remove no longer allocate an absent component pool. `eachMutable`
  traverses packed arrays without a snapshot allocation; callbacks may change
  values but **must not structurally mutate the World**, including collision-query
  callbacks. Particle update/reset use it. Original mutation-safe `each` remains
  available with reusable, tracked per-thread snapshot buffers (see below).
  New high-water counts can still grow unsealed scratch; other systems are not all migrated.
- `MaterialTextureCache` lazily constructs a 128-slot LowMemory ResourceCache.
  Each resident path variant owns one strong handle; GLuint fields are borrows.
  Upload transfers ownership via `adopt`, failures keep ownership with the caller,
  and an upload guard handles map-allocation failures. Eviction releases one handle
  and pumps at most one deletion. Other resident path entries remain referenced.
  Clear/project switch releases all entries before dropping the cache. Shutdown
  must still happen while GL is current to actually delete GPU objects.
- Already-uploaded textures have zero persistent CPU payload; core slot metadata
  is tracked as Core, GPU bytes appear in the cache diagnostics. Texture path/worker
  containers and decoded transient bytes remain outside the new CPU tracker.
  Cache hit/miss counters measure request/findPayload calls; adopted texture lookups
  still use the legacy path index and do not contribute to those counters.
- Normal resident texture lookups use transparent path+suffix views without
  constructing a temporary key string. Cached generation/preload-retain lookup
  also uses views. Hot-reload polling, misses, streaming and failure strings still
  allocate and use the legacy job pipeline; this is **not** an allocation-free
  whole renderer. Map entries themselves are variable-size long-lived storage.
- Worker decode moves the STB pixel allocation instead of copying full RGBA into
  a second full-size vector. Encoded input is freed before filtering. Each mip
  reduction owns its allocation with a matching deleter. CPU pixels are freed
  immediately after glTexImage2D, before glGenerateMipmap. At 4096x4096 RGBA this
  eliminates one explicit **64 MiB duplicate**, not a measured RSS reduction.
- Live particle storage is now fixed-capacity SoA (details below). Public mesh asset handles, material/property caches, remaining shader systems,
  real package export integration and level root arenas still need adoption. Existing texture admission can synchronously evict several old
  entries under pressure; a global per-frame unload byte/time budget is unfinished.

### Live fixed-capacity particle SoA

`ParticleSystem::particles` is now `ParticleStorage`, one tracked 64-byte-aligned
allocation holding ten float arrays: position xyz, velocity xyz, age, lifetime,
size and rotation. Count/capacity use uint16. No particle has its own heap object.
The effective per-emitter limit remains 10,000 (the previous simulation limit),
with the existing 50,000 active-particle scene ceiling. Growth is **never** performed
by `step`: it uses indexed values, stable in-place survivor compaction and bounded
push operations. Rendering gathers values from the same storage. Dense particle
indices are transient internal indices, not externally retained handles.

`World::add` prepares opt-in component storage before attaching it. Project decode,
prefab cloning, editor creation, settings/preset application, multi-edit, clipboard
paste and Lua settings changes preserve a prepared capacity. Direct C++ callers
changing maxParticles must explicitly call `prepareStorage`; otherwise simulation
safely clamps to existing capacity and drops excess emissions, without allocating.
A standalone ParticleSystem not attached to a World must be explicitly prepared.

Copies preserve capacity and live values for Undo and Play rollback; moves transfer
ownership. This makes snapshot particle buffers visible in both the Particles
budget and the World's storageBytes used by history admission. It does not erase
snapshot data or silently change rollback behavior to save memory. Empty settings
objects allocate nothing. Stopping/clearing retains capacity for allocation-free
replay; removing the component/destroying its World returns the block.

The Particles default is now **8 MiB**, within the unchanged 96 MiB aggregate cap.
This covers reserved buffers, snapshot copies and renderer staging, not just live
particles; many oversized inactive emitters can exhaust it. Reconfiguration may
need old+new capacity temporarily to provide exception safety. Exceeding the cap
rejects allocation instead of falling back to untracked storage. Inspector creation
and presets show errors; Lua creation/settings/presets report script errors. The
full editor Undo/admission path still needs target-runtime exhaustion validation.

The particle renderer reserves its 10,000-instance staging vector once, using the
new tracked STL adapter; shutdown returns it. The normal startup/Play preload loop
warms particle rendering for levels containing emitters. Draw no longer calls
reserve. Runtime introduction of the very first emitter may still trigger the
existing one-time shader/sprite initialization. Streaming textures and GL/driver
allocation remain separate concerns; no whole-renderer no-allocation claim is made.

The shared Budget is initialized before worker-pool statics in editor/player so
it outlives jobs during teardown. Thread safety applies to accounting only, not
World mutation, cache callbacks or the diagnostic cache/level registries.

### Live ECS component pages and bounded mutation

`World::Pool<T>` stores values in `LowMemory::PagedStorage<T>`, not a relocating
std::vector<T>. Backing pages contain 64 raw slots; only occupied slots construct T.
Append does not relocate existing objects. Dense swap-remove retains/reuses the
last freed slot, keeping hot iteration packed; references to removed/moved values
are still invalidated. Raw pages are released with the owning pool/World. This
packed pool uses free-tail reuse, not the standalone Pool's linked free list.

Each pool's owner/sparse indices are uint16 (65535 sentinel). Page buffers, pointer
tables, index vectors, polymorphic pool objects, generation/free-slot arrays,
occupancy bits and the World's pool table are charged to **Entities**. World
headers allocated externally/on the stack and component-owned strings/vectors
remain separate unless they opt into tracking (particle payloads already do).
The default Entities ceiling is 24 MiB to allow overlapping live/staged/Undo
Worlds. Subsystem ceilings are not pre-reserved quotas and can sum above the
unchanged 96 MiB aggregate ceiling; both limits are enforced on each allocation.

Automatic growth occurs only on the existing structural attachment paths in
unsealed Worlds, in page-sized batches. It is not a guarantee of no heap work in
all gameplay frames. To enforce bounded mutation for prepared trivial components:

```cpp
World world;
world.reserveEntities(1024);
world.reserveComponents<Transform>(1024, 1024); // values, addressable entity slots
world.reserveComponents<MeshRenderer>(512, 1024);
// Add initial entities/components here. Reserve every type scripts may attach.
world.sealStorage(1024);
// Existing/reused entity and component slots are allocation-free until full.
// Unreserved types or exhausted capacities throw instead of silently growing.
```

`sealComponentPools()` and `sealEntityStorage(limit)` can also be used separately;
`unsealStorage()` enables explicit editor/reconfiguration growth. Destruction and
reuse stay within prepared metadata capacity in sealed mode. Constructors, copied
strings, prefab payloads and explicit particle configuration can still allocate:
sealing controls storage growth, not arbitrary component code. `each()` uses
reusable tracked structural-mutation snapshots; `eachMutable`/`eachReadOnly` avoid
snapshots entirely.

Full snapshots preserve sealed capacities; restoring a full snapshot is itself
allocation-capable. Sparse Undo/delta restores are explicit allocation-capable
operations and reapply the checkpoint seal afterward; reserve spare capacity again
before simulation if a sparse checkpoint did not retain it. Failed component value
construction does not publish a sparse index. Sealed copyEntityFrom preflights
needed types/capacities before removing destination values, and ignores unrelated
source pools rather than growing the target's pool table.

**Default editor/player Worlds remain unsealed** to preserve existing dynamic
prefab/script spawning. Automatic reservation planning from level/prefab/script
requirements and enabling a strict bounded gameplay profile remain unfinished.
This change migrates actual component backing and accounting, not every gameplay
mutation to an allocation-free schedule. Page rounding can increase tiny/sparse
Undo snapshot storage versus the old vector representation; measurements must
include that trade-off, not just pointer stability or fewer allocations.

### Main-renderer mesh and linked-program ownership

`GlObjectCache` is a render-thread/context-affine adapter over ResourceCache. It
lazily reserves 4,096 fixed ownership slots for each Renderer that initializes.
A handle owns one reference; raw GLuint values are borrows. The same GLuint/type
is shared by retaining its existing handle; buffer, VAO and program namespaces
are distinct even when their numeric GLuints match. Last release queues deletion;
`pump(N)` invokes at most N delete callbacks. Capacity failure does not take
ownership from the caller. There is no dynamic slot-table growth.

Renderer createMesh/cloneModelMesh now adopt their VBO/EBO/VAO objects after upload.
Exception guards clean partially uploaded objects and failed metadata publication.
Animated cloning clears the copied ownership tokens before allocating independent
VAO/VBO objects, so it cannot accidentally release the source's buffers. The
existing rejection of indexed animated clones remains; no new sharing assumption
is introduced. Already-shared buffers can be retained through the ownership API.

The main lit/unlit linked programs are owned by the same cache. Temporary shader
compile objects/source strings keep their existing short lifetimes. This is GL
object ownership, **not** a complete hash-keyed shader-source/material asset cache.
Other effect/terrain/skinning/auxiliary objects have not all been migrated.

Raw mesh fields remain available to existing draw code. The mesh metadata vector
is now charged to Meshes via TrackedAllocator and returned at renderer shutdown.
Editor-grid VBO resize updates the owner's reported GPU bytes. CPU worker upload
vertices are freed immediately after successful mesh publication; separate CPU
records needed for collision/CPU skinning remain, rather than breaking those APIs.

Model-cache trimming, project clearing and renderer shutdown release handles
instead of independently deleting owned GL objects. Mesh releases defer deletion
until `Renderer::beginFrame()`, which pumps at most 12 GL object deletes once per
application frame, not per viewport. Program teardown and full shutdown are
explicit context-current draining boundaries. Texture/auxiliary GPU and CPU model
record eviction remain separate, so this is **not yet a whole-engine unload
budget**. Deferred driver reclamation can overlap a newly admitted upload.

Reported VBO/EBO bytes are logical uploaded storage, not driver allocations; VAO
and program driver memory is unknown, not physically zero. CPU ownership metadata
is charged to Core. OpenGL may defer actual reclamation while an object remains
bound/referenced. Do not infer process RSS or precise VRAM from these counters.

Public MeshHandle is now a 32-bit packed 16-bit index/generation, retaining
UINT32_MAX as invalid and generation zero for initial built-in IDs. Renderer
checks generation at public bounds/draw entry points. Released metadata slots
can be reused with a new generation; exhausted generations retire rather than
wrap. A renderer epoch survives shutdown/reinitialization to reject stale handles
from an earlier initialization. Handles are local to their Renderer, not portable
across different renderer objects. Primitive-only editor/water geometry switches
use the slot index; project serialization still compares current built-in handles.

These are **validated borrowed mesh handles**. Resolved MeshRenderer components
now additionally hold runtime-only strong GL-object leases (see the consumer
lease section below); copied Undo components retain those leases. Full mesh
asset/CPU metadata ownership and other resource types still require migration.
The protected-model policy is retained alongside lease-aware pressure eviction. Runtime model records,
material property strings and most asset maps remain outside the persistent CPU
tracker. Material cache **nodes** are now tracked under Materials and have LRU
replacement at 1,024 entries; returned material values remain independent copies.

### Frame admission and reusable mutation traversal

The application calls Renderer::beginFrame once in both editor and player loops.
It resets the async main-model upload allowance (one per frame) and main material
texture allowance (one per frame), and drains at most 12 deferred mesh-object
releases. Neither drawing another viewport nor polling preload resets these
allowances. Main-renderer draw-time model/texture requests are nonblocking; a new
runtime asset may be pending until a later frame. Existing preload gates initial
scene resources. Explicit blocking APIs, other effect/terrain caches, CPU decode,
GPU skinning and a single large upload are not globally time/byte bounded.

`World::each` now borrows an independent reusable packed-ID buffer for each
nested call, up to eight levels per thread. Buffers are Frame-tagged, retain their
high-water capacity, and preserve generation checks under destroy/reuse. During
setup, `reserveTraversalScratch(maxEntities,nesting,true)` reserves and seals
buffers; overflow throws before callbacks rather than falling back to the heap.
Without explicit sealing, first use/new high-water counts can allocate.
`releaseTraversalScratch()` requires no active callbacks and returns all backing.
Main-thread shutdown releases it; worker TLS destruction releases worker scratch.
This is reusable scratch storage, not a claim that all engine frame allocations
are eliminated. Budget failure on an unusually large worker scratch is explicit.

LevelSystem::prepare now reserves 256 spare entity metadata slots and 64 spare
component slots for each decoded pool before publication (clamped at 65,535).
This reduces initial simulation growth without forbidding dynamic prefab/script
component types. The World is deliberately **not automatically sealed**: a strict
level capacity/type manifest is still needed for a whole-frame hard guarantee.
Actual World/page/component ownership is not yet rooted in a level arena.

### Actual exported-package loading

New exports default to 1 MiB chunks (previous user-selected chunk sizes remain
honored). Each chunk is a little-endian decoded-size u32 followed by an LZ4 raw
block, authenticated/encrypted with the existing Monocypher envelope and labeled
in the manifest as compression=lz4. Upstream BSD-2-Clause LZ4 v1.10.0 is vendored;
no installed SDK/library is required. Legacy raw/Zstandard exports remain readable.

The player maps encrypted regular files read-only, rejects symlinks/reparse points
and oversized files before mapping, authenticates before decode, and caps expanded
chunks at 64 MiB. Empty/directory inputs fail. The decrypted manifest buffer is
released before chunk loading; the previous decoded chunk is freed before opening
the next. Mapped pages are OS-resident memory, **not zero RAM**. Concurrent external
writers/truncation of mapped package files are unsupported.

Encrypted exports still materialize private runtime files so existing path-based
asset/physics/audio APIs keep working. This is not a zero-copy asset VFS or direct
LMPK export integration. Changing that requires migrating those consumers, not
silently bypassing package authentication or changing source assets.

## Observed manual verification

`docs/manual/low-memory.cpp` is a manually invoked developer exercise (no automated
test target or CTest registration). Its debug build ran successfully on Linux:
arena alignment/reset/exhaustion, stale pool handles, typed destruction, resource
sharing, 100 load/unload cycles, level block release, raw LZ4 overlapping match and
malformed output size, budget rejection and clean final accounting. Read-only Linux mapping and the supplied budget config
also loaded successfully. The manual exercise passed with AddressSanitizer and
UndefinedBehaviorSanitizer enabled. Editor/player C++17 syntax checks passed.
These are not
measured whole-engine steady-state allocation counts or GPU performance results.
The existing history-deltas manual passed after the Entity ABI change. A separate
`docs/manual/compact-ecs.cpp` walkthrough observed zero global-new calls over 100
mutable/read-only/missing-component traversals, plus snapshot restore, reused IDs
and 65,536-generation retirement behavior. Full Windows runtime/export, package
mapping with real game packages, texture GPU execution/hot reload and visual panel
verification remain pending.

`docs/manual/particle-soa.cpp` also passed with ASan/UBSan: fixed capacity,
stable compaction/motion, snapshot rollback, explicit resize, concurrent worker
allocation/accounting, and all particle bytes returned. Across 1,000 simulation
steps plus repeated pre-reserved staging fills, regular/aligned global-new counters
remained unchanged and the tracked peak did not grow. This is a display-free
manual exercise, not an automated test target or proof about the full frame loop.

`docs/manual/paged-ecs.cpp` passed with ASan/UBSan: append address stability,
throwing construction/destruction, sealed capacity rejection, cross-World copy,
full snapshot restore and zero retained Entities bytes. Regular/aligned global-new
counters and tracked peak stayed unchanged over 1,000 prepared component remove/
add and entity destroy/create cycles. The existing history-deltas walkthrough
passed after the migration; sparse history retained 1,128,664 bytes versus its
893,084-byte baseline in that exercise (not process RSS). No automated test target
was added/run. Windows runtime, full desktop/export and memory-pressure behavior
remain pending.

`docs/manual/gl-ownership.cpp` passed with ASan/UBSan using stub GL deletion
functions: shared refs, object-namespace isolation, deletion only after last release,
stale-handle rejection, unchanged caller ownership on capacity failure, resized GPU
accounting, bounded pump and 1,000 ownership cycles with no counted allocations.
Tracking returned to baseline. This does **not** validate a real GL context,
rendered images, model animation/hot reload, or driver memory reclamation. Final
editor/player/renderer/materials/scripting C++17 syntax checks passed; full desktop
link/export and Windows GPU validation remain pending.

## Target RAM measurement checklist

- [ ] Build the **standalone player**, C++17 Release/MinGW or Linux Release,
  poisoning disabled. Record executable, compiler, architecture and driver versions.
- [ ] Record baseline empty-player and empty-editor separately; don't use editor
  overhead to infer shipping-game minimum RAM. Use the same representative scene,
  texture dimensions/compression, audio, scripts and physics on both platforms.
- [ ] Windows: use Task Manager Details / Process Explorer for Working Set,
  Private Working Set and Private Bytes. Capture the load high-water externally
  (Performance Monitor process counters) as well as after-load steady state.
  Mapped files and shared driver pages make these different numbers.
- [ ] Linux: inspect `/proc/<pid>/smaps_rollup` (Rss, Pss, Private_Clean/Dirty),
  `/proc/<pid>/status` VmRSS/VmHWM and VmSize. Use `/usr/bin/time -v` for an
  independent peak RSS. Do not confuse reserved virtual space with resident RAM.
- [ ] Take snapshots before load, during decompression/upload, after load, after
  30–60 seconds idle, after unload, and after ten repeated load/unload cycles.
  Record arena used/capacity/high-water, budget peaks, live resource counts and
  cache hit rate alongside OS data. Driver reclamation may be delayed.
- [ ] Exercise budget exhaustion, all-pinned resources, pool saturation and stale
  handles. Verify recoverable failures rather than fallback heap growth. Retry
  cache admissions only after bounded pump eviction, not a busy loop.
- [ ] Profile both CPU transient bytes and GPU backing; verify callbacks discard
  decoded vertex/pixel copies after upload and retain no scratch pointers. Bound
  each loader step by bytes as well as the callback count.
- [ ] Use a heap profiler on a **separate debug run** to confirm no allocation in
  adopted steady-state arena/pool/cache/SoA paths. Existing engine/ImGui/driver
  allocations must be attributed separately; callbacks are part of the audit.
- [ ] Run the poisoning/leak build separately, ensure caches die before GL teardown,
  and check no live references/tagged bytes remain. Do not use poisoned RSS as the
  production footprint: memset intentionally commits/touches pages.
- [ ] Only claim the 100–200 MiB target after peak as well as steady-state process
  measurements fit. If baseline/legacy systems exceed headroom, migrate them or
  reduce content; changing this tracker cap alone will not reduce their memory.

## Continuation verification and open work

Additional manual ASan/UBSan walkthroughs passed:
- `package-streaming.cpp`: actual mounted authenticated LZ4/zstd/raw envelopes,
  cross-chunk files, runtime cleanup, tamper rejection and bounded regular mappings.
- `traversal-scratch.cpp`: 1,000 nested mutation cycles without global-new calls or
  tracked peak growth after reservation; generation-safe snapshots, sealed
  exhaustion/unwind, clean tracking, mesh identity generation retirement (no GPU).
- `material-cache.cpp`: 1,025 materials through 1,024 LRU entries; bounded tracked
  node storage, value lifetime after eviction and clear returning tracked bytes.
- Core, paged ECS and stub-GL ownership regression walkthroughs passed again.

A full `-DPRECOMPILED_LIBS=True` configure was attempted but the dependency archive
fetch failed with TLS unexpected EOF. No SDK-root workaround was substituted.
Final broad C++17 syntax checks are recorded in `.cache/low-memory-continuation-syntax.*`.
Windows MinGW, full Linux link, real-GPU rendering and actual total-process target
measurements remain unverified. No automated tests or test targets were added.

Still open: strong per-consumer mesh/material/effect asset references; remaining
shader caches; whole-engine byte/time admission and LRU scheduling; actual level
root arenas with rollback/Play lifetimes; direct mapped asset VFS/LMPK exports;
strict automatic capacity/type manifests; remaining frame heap growth and nested
asset accounting; measured 100–200 MiB load/steady/unload behavior. These are not
represented as complete by the available manual results.

### Shared bounded pressure reclamation

The legacy resident-cache coordinator no longer allocates a temporary std::set
for stalled participants during each admission. A per-participant admission stamp
skips a no-progress/pinned cache for that admission only; subsequent admissions
can retry it. Registration and diagnostic breakdown remain setup/UI allocations.
Detailed reclaim logging and exception construction can still allocate; this is
not a whole-program allocation-free claim.

Renderer::beginFrame resets a **shared allowance of eight reclaim callbacks** for
models, material textures, audio and animation. The isolated loading loop resets
it once per loading work/presentation step. Self-trimming via Client::reclaim uses
the same allowance as cross-cache admission. No-progress and throwing callbacks
are charged; exhausted allowance throws the distinct ResourceBudget::Deferred.
Oversized/protected working sets still produce ordinary budget errors. Callbacks
must not reenter admission or mutate participant registration. These APIs and the
legacy registry remain main-thread-only.

Model trimming now releases one mesh/associated skinning entry, one runtime
record, or one prepared/skinning source per callback instead of draining an
entire cache. Texture, audio and animation pressure paths use the same shared
counter; direct audio/texture private-budget eviction no longer bypasses it.
Protected-model prefix checking no longer constructs a temporary path string.
GPU source teardown may issue several GL deletes and scanning/accounting can be
linear in the cache size. This caps logical entries/callbacks, **not** bytes,
elapsed time, destructor work, or all engine GPU deletion. Explicit clear,
shutdown, hot reload and non-pressure cache limits still have separate behavior.
True resource-level LRU for every legacy cache is also unfinished.

Models, material textures and asynchronous animation clips now keep consumed worker results in PendingResource
queue entries while admission is deferred. The existing model/texture two-job and animation four-job queues bound
staging-result count (not decoded byte size); no new promise, staging copy or
re-decode is required on retry. Failed futures are erased once. Preload sees these
as pending rather than terminal failures. Explicit synchronous model requests
propagate Deferred if they cannot progress without a new frame, instead of
spinning until timeout. Asynchronous animation commands remain queued when admission is deferred;
ready clip data is not moved until its admission succeeds. Audio voices render a
silent block and retry instead of receiving a false Stop/Finish on Deferred;
audio decoding can still be repeated. Explicit bulk-preloaded audio/animation
publication and full transition rollback remain separate unfinished paths.

`docs/manual/bounded-reclaim.cpp` passed under ASan/UBSan: 1,000 successful
pressured admissions without counted global-new calls with diagnostics disabled;
no-progress protection, shared callback cap (including own-cache requests),
next-frame retry, throwing callback accounting, oversized rejection and repeated
access to the same move-only decoded result without retry allocations. This
manually exercises coordinator/backpressure primitives, not real driver latency
or every audio/animation publication rollback path. The profiler low-memory panel
now displays shared reclaim callbacks used/remaining.

The existing `resource-budgets.cpp` manual was rebuilt and passed with real
null-device audio cache code: CPU/GPU pressure, protected voice rejection,
model admission reclaiming idle audio and clients detaching cleanly. Broad
editor/player/renderer/material/level/scripting/export syntax checks passed after
these changes; real GPU timing, full builds and Windows validation remain pending.

### Renderer-bound consumer mesh leases

New files: `src/memory/resource_lease.hpp/.cpp`. ResourceLease owns up to three
retained cache handles and shares a small lifetime domain, lazily allocated once
per GL cache with the tracked Core allocator. Copy/assignment retain the handles;
move transfers them; destruction releases without invoking GPU deletes. Copies
and moves require no allocation after the domain is created. Partial retention
failure rolls back acquired references. This domain and cache are main-thread
objects: do not copy/destroy bound components or snapshots on worker threads.

MeshRenderer now has a runtime-only `meshLease` field, kept outside serialization
and history fingerprints. The renderer binds valid existing handles before model
admission, then rebinds the resolved imported/animated meshes before draw gathering.
It avoids rebinding an unchanged handle/domain. Structural ECS copies, duplication,
full/sparse Undo snapshots and restore use normal component copy/destruction, so
already-bound components keep their GL objects alive. Normal pressure eviction
skips mesh entries whose VAO has a consumer reference in addition to its owning
renderer-table reference. Destroying components or releasing Undo snapshots
returns those references; ordinary pressure eviction can then reclaim the entry.

Raw MeshHandle remains a four-byte renderer-local **borrow**, not an owning type.
For custom C++ consumers, Renderer::retainMesh(handle) returns an explicit lease;
Renderer::assignMesh(component,handle) acquires it before changing the component.
Direct public-field assignments are synchronized on the next renderer draw, not
intercepted at assignment time. Fresh worker-decoded components do not acquire
main-thread cache references. Components snapshotted before their first binding
therefore do not yet carry leases. Direct custom meshes remain table-owned as
before. This is a staged, renderer-bound consumer migration, not a blanket claim
that every raw-handle producer immediately creates a strong asset owner.

GlObjectCache invalidates its domain before cache destruction. Explicit renderer
shutdown still forcibly drains GL resources with a current context, regardless
of retained snapshots. Late lease release/copy then accesses only the surviving
CPU domain and cannot dereference the deleted cache or call GL. A new renderer
initialization gets a distinct domain, so old snapshots cannot pin new objects.
Live lease destruction only queues release; the existing frame pump performs GL
deletes. Explicit cache clearing/hot reload can invalidate mesh metadata while
snapshots still hold old GPU resources; their lease bytes remain visible in GL
cache statistics but legacy model-map estimates may omit detached payloads.

This protects mesh VBO/EBO/VAO lifetimes, not CPU model records, skinning source
metadata, material paths or auxiliary shader objects. Cache-owned base references
still keep unused meshes warm until pressure/clear; immediate whole-asset unloading
at last consumer release is not implemented. Other resource ownership and actual
level-root arenas are still open. Added lease state increases component size;
measure scene/snapshot totals rather than assuming a free memory reduction.

`docs/manual/resource-leases.cpp` passed with ASan/UBSan and stub GL dispatch:
partial-retain rollback; live MeshRenderer World snapshot/restore and last-owner
lifetime; 1,000 lease copy/move/self-assignment cycles without counted global-new;
deferred last release; forced context-current cache teardown; safe destruction
and copying of a late retained snapshot lease; tracked memory returned to baseline.
It does not validate a real GL context, rendered hot reload, every editor-history
workflow or total process RAM. Broad integration syntax and independent Core/GL
warning checks passed. No automated test targets were added.

## Model/material/texture ownership extension

`src/models/model_ownership.hpp` introduces immutable ModelAssetOwnership dependency
sets. Publication stores shared immutable RuntimeModel records (including their
existing shared skeleton data) and a per-request set of those records. Record
objects and dependency-set nodes/control blocks are Meshes-tagged. Existing nested
record strings/vectors retain their allocator types and are not fully tracked.
A failed publication is no longer considered ready merely because its GPU mesh
was inserted: both the mesh and dependency set must exist before queueModel returns
ready. The final set is published only after skin-source publication succeeds.

Resolved MeshRenderer components now retain modelLease and materialLease in
addition to mesh/shader/texture GPU leases. Normal component copy, full/sparse Undo
and destruction share/release them without copying the underlying metadata. Normal
model pressure eviction considers retained dependency sets, including child records
and animated clone roots, before freeing meshes or skinning sources. Runtime records
are erased only when their map reference is the last reference. Explicit cache
clear drops cache references, while independent CPU material/model owners can
outlive the cache safely. Heavy upload vertices/weights are not added to the retained
CPU dependency set; their established upload/release path is preserved.

MaterialAssetCache::acquire returns shared immutable properties; legacy get still
returns a value for compatibility. New/hot-reloaded versions are allocated with
the Materials-tagged allocator; older versions survive as long as a component or
snapshot owns them. The 1,024-entry LRU skips externally retained entries and reports
an active-set error rather than evicting a pinned material. Clearing the path cache
cannot invalidate those immutable CPU properties. Warm acquire/copy does not
allocate; file revalidation and loading, and legacy value copies of strings, can.

The component's shaderLease retains the main lit or unlit linked program. The
textureLease retains up to four already-resident variants: diffuse, normal, direct
lightmap and indirect lightmap. It does not trigger decoding on its own. Texture
pressure eviction checks cache references as well as current-frame use. Material
hot reload refreshes the component's resident texture set; older snapshots retain
their independent versions. ResourceLease now supports four handles, still with
no copy-time allocations. Texture domains invalidate before forced context-current
cache teardown, just like the mesh/program domain.

The public C++ API now includes retainModel(path), retainMaterial(path) and
refreshAssetOwnership(component), alongside retainMesh/assignMesh. retainModel is
nonblocking and returns empty while demand loading is pending; the returned owner
pins the published dependency graph. Direct raw field edits remain borrowed until
explicit refresh/assignment or renderer resolution. Worker-decoded components must
not acquire main-thread GPU references on worker threads. CPU immutable shared
owners can be copied independently, but a component containing GPU leases as a
whole remains main-thread-affine.

Current boundary: this extends the **resolved MeshRenderer asset stack**, not all
engine asset systems. Terrain/particle/decal/skybox/cookie/effect texture owners and
auxiliary shader programs retain their existing subsystem/context ownership. Bare
MeshHandle remains a borrow, and a snapshot taken before the component is resolved
cannot retain an asset that has not loaded. Warm cache base references remain until
LRU pressure or explicit clear; whole-engine immediate last-consumer unload is not
implemented. Explicit context teardown intentionally frees GPU objects even if an
Undo owner remains, while keeping late destruction safe. Detached versions can
outlive legacy path-map memory estimates; tracked objects and GL cache statistics
are only partial process accounting. These limitations prevent calling the entire
engine's asset-ownership conversion complete.

The material-cache ASan/UBSan manual now additionally passed immutable hot reload,
CPU model/material survival through live ECS snapshot/cache clear/restore, a fully
pinned 1,024-material rejection and admission after releasing one owner. The lease
manual additionally passed four-handle GPU groups and program retention under
1,000 allocation-free copy cycles, with stub GL only. Broad integration syntax
checks passed; actual material-texture upload/eviction rendering, hot reload visuals,
Windows builds, full desktop linking and target process RAM remain unverified.

## Auxiliary asset consumers and ownership inventory

The following runtime consumers now retain resident texture resources instead of
only keeping GLuint borrows returned by a cache:

| Consumer | Durable owner / snapshot behavior |
| --- | --- |
| Particle image | ParticleSystem::textureLease; bundled procedural sprites stay renderer-owned |
| Decal image | Decal::textureLease |
| Light-shaft baked image | LightShafts::textureLease |
| Terrain diffuse/normal/material | Terrains::Layer textureLease + immutable materialLease |
| Terrain lightmap | Terrains::Data::lightmapLease, shared with the CPU terrain data |
| Grass texture | FoliagePrototype::textureLease |
| Tree part textures/geometry | Prototype retains shared part bundle; parts retain textures |
| Spotlight cookie source | SpotLight/LightSettings::cookieLease; generated atlas has one renderer owner |
| Skybox/cubemap/HDR | Skybox::assetLease retains texture + VAO + linked program |
| Mesh assets | Existing mesh/model/material/shader/texture owners described above |

ResourceLease binding only retains already-resident resources; normal existing
loading paths remain responsible for decoding/admission. Settings serializers
and history fingerprints do not write these runtime ownership fields. Copying
an already-resolved component retains its owners. Shared terrain Data retains
its layer/lightmap owners once per shared data object rather than making an
extra resource copy for every terrain component/snapshot.

Foliage geometry now uses shared part bundles retained by prototypes. Normal
pressure eviction selects only bundles with no prototype/snapshot owner, uses the
shared reclaim allowance, and releases one bundle per callback. It participates
in the existing resident-budget coordinator; the 64-entry and existing vertex
limits remain. Part publication reserves the existing 32-part bound before GL
uploads and releases uploaded objects on publication failure. Admission can
still overlap temporary uploaded geometry; no strict driver peak is claimed.
Explicit project/revision clear invalidates the derived GPU bundle and rebuilds
it on demand; it is not an archive of prior external source-file contents.

SkyboxRenderer now has a small fixed 32-slot GlObjectCache, covering its linked
program, VAO and retained texture versions. Texture object names get their own
namespace in GlObjectCache, separate from buffer/VAO/program numeric names.
Clearing/replacing a sky texture releases its cache reference instead of directly
deleting an object retained by a snapshot. The small cache pumps deferred releases;
full shutdown invalidates its domain and forcibly deletes with the context alive.
Its reported texture bytes are a logical four-bytes-per-texel estimate, not measured
driver storage. Other pass-global programs, render targets, generated particle
sprites, cookie atlases, terrain chunks and transform-feedback scratch remain
**single renderer-owned, context-affine derived resources**. They are not
component-owned file assets and are never transferred to worker/snapshot ownership.
Their existing shutdown/invalidation code remains authoritative.

### Worker-capture safety (supersedes earlier main-thread-only lease notes)

Job captures can contain copies of resolved settings/components, including skybox
settings. ResourceCache now serializes its operations and statistics with a mutex;
LeaseDomain synchronizes invalidation with retain/release. Copying/destructing an
independent lease on a worker therefore only changes CPU reference state; it never
loads, pumps or deletes GL objects. Cache owners invalidate the domain before
forced render-thread destruction, waiting for an in-flight lease operation to
finish. Late workers then observe a closed domain and cannot call a dangling cache.

This does **not** make concurrent mutation/copy of the same World/component safe.
Create worker captures/snapshots from a stable source, and use independent copies.
Path maps, uploads, loader scratch, cache registration/diagnostic registry iteration
and the resident-budget coordinator are still owner-thread APIs. ResourceCache
callbacks must not call back into that cache while its operation lock is held.
Detailed logging/exception paths can allocate, but normal reference updates do not.

The expanded stub-GL ASan/UBSan manual passed auxiliary particle/decal/shaft/light/
terrain/sky component snapshot lifetimes, concurrent worker lease copies while the
main thread pumps, worker snapshot destruction, and worker lease cleanup after
forced cache teardown. It also checks equal numeric texture/program/buffer names
and clean tracked memory. Core allocator/cache manual was rebuilt and passed with
the synchronized cache. Broad editor/player/renderer/skybox/level/scripting/export
syntax checks and independent core warnings passed. These are not real-GPU visual,
latency, Windows or full-export validation.

### Remaining policy/validation boundaries

Bare MeshHandle and GLuint values are still explicit **borrows**. A custom C++
consumer must retain an owner or use the assignment/binding APIs; copying an integer
is not an ownership operation. Unresolved path assignments cannot retain a resource
that is not loaded yet. Cache-owned warm references remain subject to bounded
pressure eviction/clear, not immediate eviction on every last component release.
The engine-wide strict immediate-last-consumer-unload policy and interception of
all direct public field edits have not been implemented. Thus the runtime ownership
inventory is substantially covered, but those stronger policies must not be
represented as complete. Whole-engine byte/time streaming, level-root arenas,
full platform/GPU builds and measured total-process RAM remain separate open work.

### Ownership policy decision and edit reconciliation

The selected policy is now explicitly **bounded warm caching**, not unconditional
immediate last-consumer unload. See [asset ownership](../asset-ownership.md) for
assignment APIs, exact reconciliation boundaries and the raw-handle inventory.
Renderer::assignModel/assignMaterial complement assignMesh for explicit custom
C++ assignments. Public field compatibility is retained; reconciliation is at the
next invoked renderer synchronization, not an interception of the write itself.
Inactive/culled auxiliary selections now reconcile before visibility checks;
skybox selection changes preserve older snapshot owners and use exact string
comparison (1,000 unchanged reconciliations passed without new allocations).

### Shared streaming allowance (new)

See [shared streaming admission](../streaming-budget.md). The shared coordinator
now also resets a configurable byte/operation/time allowance; cache instances
cannot reset it independently. Texture/model/skybox/audio publication and terrain/
foliage rebuilds participate, as do reclaim callbacks. Blocking model/texture/
skybox worker waits and render-thread pool-full decode fallbacks were removed.
Pending decoded results survive ordinary admission deferral.

The manual sanitizer check passes 1,000 streaming admission cycles without
successful-path allocations and the integrated syntax pass is clean. This is a
cooperative allowance with a reported one-oversized-atomic-operation exception,
not strict byte/time slicing. Remaining boundaries include resumable large
uploads/imports, central staging-byte admission and fairness. See the linked
inventory before treating “global bounded streaming” as fully complete.

### Actual World roots (supersedes primitive-only ECS arena boundary)

World component pages now come from a lazily allocated segmented linear root.
Level adoption transfers it; independent full/sparse checkpoints get fresh roots;
failed full restore is staged before publication. Play Stop consumes the saved
root rather than allocating another ECS copy. LevelSystem samples loaded root
usage after pool reservation, and the low-memory panel shows the active World.

See [level roots](../level-roots.md) for destruction order, explicit unload,
tracked-budget interaction and the manual sanitizer results. This migrates actual
ECS page backing, **not all nested component payloads or whole-level memory**.
The root load sample is not a whole-transition/process load peak.

The follow-up level-root integration also replaces the remaining editor/player
staged level-publication copies with adoption, plus private prefab-scene entry/
exit. Reusable Undo checkpoints remain non-consuming. Aggregate atomic root
count/backing/current/lifetime-peak counters expose simultaneous live/staged/
checkpoint ECS backing in the panel. The manual root sanitizer exercise and
integrated syntax pass were rerun successfully after these changes.

### Nested level-memory coverage follow-up

ECS occupancy/generation/free-slot and pool sparse/dense indices now use the World
root allocator. Terrain payload vectors/control blocks and script-field map nodes
are charged to Level with shared/COW lifetimes preserved. Lua VM C allocator
blocks are charged to a new Scripts tag (`scripts = 32` MiB by default), including
resize rejection and release. This supersedes earlier statements that all terrain
payload and VM heap allocation is untracked. See [level roots](../level-roots.md)
for exact boundaries: general strings, physics, native binding allocations and
several other nested containers remain unfinished. Manual sanitizer checks and
broad syntax checks passed; full Lua/Jolt execution remains unverified.

### Physics allocator coverage follow-up

Custom-allocator-enabled Jolt now uses tagged Physics heap blocks with exact
backing-size metadata (including allocation header/alignment allowance). Scratch
and fallback allocations participate, alongside engine body/contact node maps.
The new `physics = 32` MiB tag is an independent ceiling subject to the existing
total. Real Jolt allocator/scratch manual ASan/UBSan checks passed, as did explicit
physics/VM source syntax checks and broad integration syntax. This does not prove
full simulation/job reset behavior or graceful OOM handling. See
[level roots](../level-roots.md) for ABI, disabled-custom-allocator and lifetime
boundaries; these allocations are physics-owned, not borrowed level-arena pages.

### Retained audio block scratch and current build attempt

Normal AudioSystem::update now reuses a stereo mix vector and 128 retained envelope
slots instead of creating a map and per-source sample vectors every device block.
Slots reserve the normal maximum 2,400-frame device block at initialization, and
fade evaluation copies only scalar state, not source strings/shot/event vectors.
Voice capacity is reserved at initialization. renderInto accepts caller-owned
scratch; the public render-by-value compatibility API remains allocation-capable.
Larger explicit/offline blocks can still grow scratch; this is not a claim that
all audio operations or callbacks allocate nothing. Resident-cache admission and
reporting include the retained mix/envelope backing. No fixed global audio staging
limit is introduced by this change.

The rebuilt real null-device audio/cache manual passed, including 100 blocks with
stable mix backing and reported capacities. This manual is not an allocation-hook
proof or a device/fade-audibility test. Broad integration syntax passed after the
mixer refactor; no automated targets were run.

A full Linux configure/build was retried with only PRECOMPILED_LIBS=True. Configure
again failed downloading the immutable Linux dependency SDK from GitHub; the
retry log is local `.cache/low-memory-full-retry.log`. Compilation/linking did not
begin. This sandbox also has no detected MinGW cross compiler or /dev/dri device.
Windows and real-GPU verification therefore remain unperformed, not passed.

### Shared image staging reservations

Material/effect texture and skybox jobs now reserve known encoded/pixel buffer
bytes against the same Staging tag before allocation. Pending payloads retain the
reservation through admission deferral; worker exceptions/cancellation release it.
Consumed futures without a decoded result are erased/requeued correctly. The
manual staging sanitizer exercise and image-path integration syntax checks passed.
See [streaming budget](../streaming-budget.md) for conservative overlap estimates,
size rejection and remaining STB-internal/non-image staging gaps.

### Asynchronous runtime PCM staging

Runtime audio jobs now retain a shared Staging reservation with decoded PCM until
cache publication/cancellation. Known output length is reserved before PCM vector
allocation, and reads cannot exceed that admitted length. The real WAV staging
ASan/UBSan manual passed output equivalence, retained retries, pressure deferral
and clean tracking. The null-device cache/mix manual also passed after rebuilding.
Level-preload audio, model/animation/JSON staging and miniaudio internal workspace
remain outside this new PCM-output coverage; see the streaming-budget inventory.

### Level-preload PCM follow-up

Short audio preloads now use staged PCM decoding, with reservation owners retained
by Transition through worker completion and cache publication. Cumulative same-job
PCM size is checked to distinguish impossible capacity from transient pressure.
Level poll and startup/Play preload now retry preparation deferral at 25 ms
intervals without resetting the original timeout or replacing the current World.
The expanded real-WAV sanitizer manual passed move/publication ownership and
same-job oversize checks. Integration syntax passed; full transition retry/device
behavior remains unverified. See streaming-budget.md for insufficient-working-set
and repeated-parse limitations.

### Animation accounting/publication follow-up

Runtime clip publication now consumes shared streaming allowance and preserves
pending decoded clips when deferred. Explicit preloaded bank handoff stays bulk.
The per-report skeleton std::set allocation was removed in favor of a fixed stack
table with exact scan fallback. A new manual ASan/UBSan exercise passed 1,000
allocation-free reports across 70 unique/96 shared skeleton entries, including
overflow deduplication. Broad integration syntax passed. This is not animation
pre-decode staging coverage or a no-allocation guarantee for pose/command updates.

### Compressed asset byte-buffer staging

Compressed JSON/CBOR loading now checks seekable encoded length before allocation,
bounds combined packed/expanded size, and charges both temporary byte buffers to
Staging. Model/animation pending jobs requeue consumed worker-deferral futures
without discarding successful decoded results deferred at publication. Real
zlib/Zstandard/CBOR manual sanitizer checks, broad integration syntax and JSON
source warning checks passed. DOM/parser/codec workspace and decoded asset payloads
remain outside complete coverage; non-seekable input is now explicitly rejected.

### Persistent asset payload arrays

Runtime model dependency/LOD/bone arrays, skeleton metadata/channel/key arrays,
shared skeleton object/control allocations, and animation track/property-key
arrays are now tracked under Meshes. Validated sizes reserve up front. The expanded
animation-accounting sanitizer manual passed shared/weak destruction, real
track/key payload accounting, failed reserve preservation, exact reporting and
clean tracking. Integration syntax passed. These are asset-owned persistent
allocations, not level-arena borrows or staging reservations; strings, evaluated
pose temporaries and decoded upload streams still need coverage.

### CPU mesh and prepared skin backing

MeshData vertex arrays, indexed-upload arrays/dedup hash backing, and prepared
skin vertex/range/influence buffers now use actual tracked Meshes allocations.
Skin preparation prevalidates/counts and reserves influences once. The manual
mesh sanitizer exercise passed ownership, cleanup, invalid input, failed reserve
preservation and retained payload checks; broad and physics/VM syntax passed.
The default Meshes cap remains 16 MiB and includes these overlapping buffers now;
large workloads may reject earlier. Native pressure recovery and actual GPU/
collider behavior remain unverified. See the level-root ownership inventory.

### Reusable skeleton evaluation workspace

SkeletonPose now exposes localInto/evaluateInto in addition to the original
return-by-value APIs. A caller-owned workspace reuses target/source TRS arrays and
an affected-node byte mask; evaluateInto reuses the caller's global matrix output.
Frozen blend poses are read by reference instead of copied. GPU skinning reuses
one sequential evaluation workspace and one bone-palette scratch vector, includes
their retained capacity in cpuBytes, and releases them in clear. These objects
must not be shared across concurrent evaluations without caller synchronization.

The expanded animation-accounting ASan/UBSan manual passed 1,000 warm evaluations
without global-new calls for bind/source-blend and frozen-blend cases, matching
legacy matrices on a one-node bind fixture. Broad integration syntax passed.
Animated multi-node interpolation, GPU output and full rendering are not verified
by this fixture. Workspace growth still allocates on larger skeletons. Existing
return-by-value APIs still allocate; the GPU per-draw pose map and matrix results
are still rebuilt, and palette upload/other rendering temporaries remain. Thus
this is partial frame-allocation reduction, not a no-allocation renderer claim.

### JSON DOM and compressed-asset codec follow-up

The shared Json alias now uses a tracked allocator for DOM objects, object map
nodes, arrays, heap-stored values, and binary payload backing. A new Documents tag
has a configurable 32 MiB default ceiling, still subject to the shared 96 MiB
aggregate. It covers live cache DOMs, copies and editor documents by actual backing
ownership, not logical estimated serialized size. String objects are counted but
std::string character allocations are NOT; JSON names/text still need coverage.
Serialized formats remain unchanged. C++ integrations assuming nlohmann::json's
exact default template type must instead use the project Json alias.

Compressed-asset zlib inflate and Zstandard compression/decompression contexts use
owned Staging allocation callbacks. Callback allocations include owned header/
alignment overhead; native frees release the charge. zlib decoding now uses an
RAII inflate stream instead of uncompress so the allocator callbacks are honored.
Zstandard uses the pinned advanced context factory API. Byte vectors retain their
existing independent accounting. Codec workspace denial becomes bad_alloc (or a
codec failure where the library reports one), not a promise of cooperative retry;
only the existing byte-vector contention path specifically signals Deferred.
Other zlib/Zstandard consumers and external codec libraries are not implicitly
covered by these callbacks. Compression return vectors/serialization scratch
still have their existing APIs and do not gain tracked backing from this change.

Manual ASan/UBSan document checks passed nested DOM copy/move, binary payload,
JSON/CBOR roundtrips, tag exhaustion and clean bytes/block counts. Real compressed
asset checks passed both codecs, including a pressure case allowing packed/plain
buffers but denying native codec workspace, with complete temporary cleanup.
Animation and mesh manuals were updated for independent live Documents usage and
passed again. Broad integration syntax and json_io warning checks passed. These
checks do not establish every application catch boundary or total-process RSS.

Memory coverage remains incomplete: component/asset/nested string buffers,
simdjson input/tape, Assimp/importer workspace, remaining native binding payloads,
other codec internals and residual scratch containers still require migration.
Do not interpret this follow-up as completion of the engine-wide coverage goal.

### Native scripting storage follow-up

ScriptArray/ScriptDeque/ScriptList/ScriptText explicitly charge their STL backing
to Scripts, sharing its 32 MiB default ceiling and the aggregate total with Lua
allocator blocks. VM console transcript deque nodes/map and text character buffers,
listener arrays, named-VM registry backing, scene entry/query arrays and task list
nodes now use those allocators. Event queue nodes/map, stored argument arrays and
subscriber/snapshot arrays are covered as well. Public postEvent still accepts
std::vector<EventValue>; arguments are moved into tracked retained array backing.
The temporary caller array and std::string event names/values are NOT implicitly
covered. Task callback strings, listener names, paths and std::function payloads
also retain their original allocation policy.

postEvent returns false on tracked admission bad_alloc, without publishing a
partial event. Listener admission drops the Lua registry ref on allocation failure
and reports a Lua error only after leaving the C++ exception handler. Transcript
allocation failure drops the diagnostic line and logs a literal warning instead
of recursively allocating a native transcript entry. Existing scene/native call
boundaries still need runtime pressure validation; these selected safeguards are
not a blanket no-throw guarantee for every native binding.

Retained container capacity stays charged after clear. Static registries/queue
storage may therefore stay live until process teardown. ScriptText changes the
C++ transcript text allocator type; data/c_str/size access remains available but
external integrations requiring exact std::string/std::deque types must adapt.
No script or on-disk interface changed.

The standalone ASan/UBSan native-storage manual passed text/deque/list/array
ownership, copy/move, shared-budget exhaustion preserving existing array data and
clean bytes/block counts. VM/event/scene source syntax and broad integration
syntax passed. This is an allocator ownership check, not a live Lua event/task/
console OOM test. The remaining string and external-workspace gaps listed above
are not closed by migrating their containing nodes.

### Retained script strings and SIMD parser envelope

Retained queued event names and string arguments, listener names and coroutine
task callback names now use ScriptText character backing. Public EventValue and
postEvent parameter types remain unchanged: postEvent explicitly converts from
caller-owned standard values to a tracked StoredEventValue variant before queue
publication. Failure destroys the partial tracked payload and returns false.
The caller's original standard-string/vector allocations and temporary emitter
values are still outside these retained-payload charges. Native-storage sanitizer
checks now also exercise copied string variants with distinct character backing.
VM/event/scene and broad integration syntax passed after the migration.

parseJson's pinned simdjson DOM path reserves a conservative Staging workspace
before parser allocation. It uses explicit capacity max(input-size,64) and depth
66, with a 16*capacity+64KiB envelope bounding the current implementation's tape,
string buffer, structural indexes, padded input, fixed-depth stacks and parser
implementation. The formula was audited against the vendored implementation;
it must be re-audited on a simdjson version/backend change. The reservation is
logical/conservative, not interception of each native allocation, and does not
cover the original caller-owned std::string. It is held until the parser and
conversion work are destroyed, including exceptional exits. Returned DOM backing
continues to use Documents; returned string characters still need coverage.

The formula is checked for overflow. Own-job workspace larger than the configured
Staging ceiling rejects terminally; shared contention throws Deferred. Consequently
the default 64 MiB ceiling can reject JSON files around 4 MiB or larger despite
the separate 16 MiB file-format input allowance. Raise explicit budgets or split
assets when appropriate. This change does not make every synchronous JSON call
site retry automatically. nlohmann direct parse/CBOR/serialization internal scratch
is not covered by the SIMD-specific envelope.

A real simdjson-linked ASan/UBSan document manual passed valid parsing, malformed
input cleanup, shared-pressure deferral, DOM/CBOR/binary roundtrips and clean
tracking. This is not an RSS test or verification of the entire scene/import
pipeline. Source-importer/Assimp workspace, general component and JSON character
buffers, paths/function captures and remaining native/authoring scratch still
prevent a complete memory-coverage claim.

### Serialization and terrain/collider scratch follow-up

Asset CBOR serialization now writes directly into tracked DocumentBytes using the
JSON output-adapter overload rather than the standard-vector returning overload.
compressAssetZstd also returns DocumentBytes, charging compressed output capacity
to Documents across return/move/publication. Its native context still uses Staging.
The legacy package manual was adapted to the allocator-aware return type. CBOR
serializer internal scratch and std::ostream buffering are NOT covered by the
output vector's allocator; ordinary direct Json::to_cbor calls elsewhere retain
their original overload behavior. Formats and compression parameters are unchanged.

Terrain chunk vertex output, full collision output, depth-pass position and height
upload arrays, simplified collider triangles and their representative map nodes,
and mesh LOD remap/index/vertex/simplification arrays now use tracked Meshes backing.
Renderer collider-debug cache vectors and consumers use the matching type. Chunk
construction validates step before division/iteration, reserves the exact vertex
count, and rejects nonpositive/nondividing/out-of-range steps. Simplification
reserves input vertex count up front; output order/triangle behavior is unchanged.
These CPU working sets share the existing 16 MiB Meshes/96 MiB aggregate defaults;
large terrain bake/collider/import tasks can reject earlier and still need complete
operation-level pressure recovery. Container-node migration does not cover their
remaining path strings or native library workspace.

ASan/UBSan mesh checks now also compare terrain chunk/bake/collision/simplification
sizes and full-detail geometry with clean tracked bytes/block counts, and reject
invalid chunk step. Real compressed asset checks passed with tracked compression
return buffers. Broad integration and explicit physics syntax passed after fixing
collider-debug consumers. LOD-authoring source syntax passed with the repository's
pinned meshoptimizer v0.22 header; no native LOD execution or GPU run was claimed.

General string characters, external importer/native allocation internals, remaining
function captures and other residual scratch still prevent a complete engine-wide
memory coverage claim. Tracked output buffers do not imply their entire producing
operation's temporary workspace is covered.

### Bounded ordinary JSON text input

readJsonFile now routes ordinary JSON text through readJsonText instead of
constructing a standard string with stream iterators and checking afterward.
The seekable reader measures remaining bytes, validates the input/streamsize bound,
checks the known input-plus-SIMD-workspace set against Staging/aggregate ceilings,
and only then allocates a tracked Staging char vector. It reads exactly that
length and rejects changed/truncated streams. As with compressed input, this is
not a transactional snapshot against same-size writes; non-seekable input is
explicitly unsupported by this file-oriented helper.

Internal parseJsonView accepts a borrowed string view and same-job input byte
count. The SIMD workspace reservation is acquired while the input backing remains
charged; impossible own-job sets reject rather than repeatedly defer. Both guards
survive DOM conversion and release on exceptions. Public parseJson(std::string)
remains source-compatible and does not claim ownership of caller text.

The real simdjson-linked ASan/UBSan document manual passed ordinary bounded reads,
input-size rejection, byte-buffer pressure deferral, impossible combined working
set rejection before allocation, malformed text, serialization roundtrips and
clean tracked state. Broad integration syntax and JSON-source warning checks
passed. File-stream/native I/O buffer overhead and DOM character buffers remain
outside these byte-vector/parser reservations, as do unrelated direct parsers.

### Engine-owned source-import storage

Source-model decode now uses Documents allocators for node lookup map nodes,
mesh-instance arrays, generated file/reference arrays, generated-document and
image tables, material/path remap table nodes, animation member set nodes and
per-vertex weight arrays. Generated encoded image byte buffers and embedded-image
ostringstream backing/str copies are tracked too. Import file-rollback path-array
backing also uses Documents. Map/set std::string character buffers and filesystem
path storage remain separate, as do JSON text characters.

The recursive node visitor is now a self-parameter lambda instead of an allocating
std::function. Texture input measures the opened stream and enforces the existing
packed-image 32 MiB limit before byte allocation. It reads exactly that length,
rejects changed/truncated input and moves tracked bytes into the generated table.
Embedded compressed and raw-image encoded size is checked against 32 MiB before
stream growth. Previously the temporary stream could grow under a 256 MiB limit
before the later packed-image check. Texture failures retain the existing import
warning/cleanup policy; allocator exhaustion is not globally reclassified as a
retryable worker deferral.

A manual ASan/UBSan OBJ/MTL/TGA decode using real Assimp passed geometry/material/
embedded image member preservation, Documents exhaustion rejection and clean
tracked bytes/block counts. Broad integration syntax passed. The linked prebuilt
Assimp library itself is not sanitizer-instrumented; these checks do NOT establish
Assimp-internal allocation accounting. Parser/importer native internals, metadata
characters and other residual payloads remain outside complete memory coverage.

### Draw-local pose reuse (non-coverage work)

GPU skinning now uses DrawPoseCache instead of clearing/rebuilding a std::map of
pose vectors each draw. beginDraw invalidates an active prefix without freeing
backing; successful skeleton/Animation identities are memoized only within that
draw. Slots are reused by encounter order on the next draw, so address reuse never
reuses a previous draw's result. The cache holds at most 256 slots. Additional
poses evaluate into one reusable uncached overflow buffer; this is not a scene
actor limit. Returned references are borrowed until the next evaluate/reset.
The cache is sequential/render-thread-owned, not thread safe.

Evaluation scratch, slot matrices and overflow backing retain high-water capacities
until clear/teardown (or explicit skin-cache purge), and are included in cpuBytes.
Larger/new skeletons still allocate during warm-up. Palette upload matrices now
reuse uploadScratch rather than a per-call vector. The existing output-palette
cache can still grow, and this change does not establish a no-allocation renderer.

The ASan/UBSan animation manual now warms 260 actors and runs 1,000 draw resets /
evaluations, covering the 256-slot cache and overflow path without global-new calls,
with stable retained capacity and bind-fixture matrix equivalence. Explicit clear
releases all reported cache backing. Broad integration syntax passed. This is a
CPU fixture, not GPU skinning, multi-node interpolation or end-to-end frame proof.
Memory-coverage migration is paused at the user's request while this frame-time
allocation work proceeds.

### Animation command backing reuse (non-coverage work)

AnimationSystem now detaches commands with AnimationCommandBatch instead of a
move-then-discard local vector. Its scope guard returns the larger empty backing
to the producer queue on normal or exceptional exit when no new commands are
queued. This preserves vector high-water capacity for subsequent frames. If a
clip is not ready, the processed prefix is erased and the deferred suffix is
swapped back without a second array allocation when the producer queue is empty.
If new commands appear during processing, deferred commands remain before them;
that exceptional/reentrant merge may still allocate. The helper is sequential,
not a concurrent queue, and preserves the existing detached-command snapshot.

The animation ASan/UBSan manual passed 1,000 warm enqueue/process cycles without
global-new calls, deferred-suffix retention, deferred-before-new ordering and
backing recovery during exception unwinding. Broad integration syntax passed.
This tests the helper actually used by AnimationSystem, not a live level/worker
command stream. New capacity growth, clip string creation/copying, clip changes,
property captures and interrupted-crossfade temporaries can still allocate; the
complete animation update/render pipeline is not declared allocation-free.
Memory coverage remains paused while pursuing these frame-allocation tasks.

### Interrupted cross-fade scratch reuse (non-coverage work)

SkeletonPose exposes blendLocalInto, shared by matrix evaluation and interrupted
cross-fade capture. AnimationSystem reuses a sequential freeze workspace instead
of allocating source/destination local poses and copying frozen source poses.
Successful capture swaps the workspace target into blendFrozenPose; the old frozen
buffer returns to scratch for subsequent captures. Non-freezing changes clear the
component buffer without discarding capacity. Scratch is included in logical CPU
reporting and released by clear/asset-root reset. Output must not alias the frozen
input or workspace.from; production uses workspace.target as output.

The expanded ASan/UBSan animation manual verifies a two-node animated hierarchy
with separate root/child channels and known blended translations. After warming
both swapped buffers, 1,000 repeated interrupted captures/evaluations make no
global-new calls and converge to the destination pose while preserving hierarchy.
Broad integration syntax passed. Rotation/scale/shear edge cases, live worker
commands, actual GPU transforms and full render allocation behavior are still
not established. Clip/property capture, copies and capacity growth may allocate.

### Property capture, hierarchy and CPU animation lifecycle

Animation property lookup/read/write now uses string_view, including Transform
special cases, avoiding temporary long std::strings on every property sample.
Hierarchy update replaces its two per-call allocating unordered_sets with indexed
unseen/visiting/done marks in reusable TraversalSnapshot scratch. Mark range is the
World entity-slot high-water count, including dead slots. Each call zeroes that
range, so this is bounded O(slot-range) work, not a claim of optimal dirty-hierarchy
updates. Nested ECS traversal uses a distinct existing scratch slot. New slot/
nesting high-water growth can still allocate unless explicitly reserved/sealed.
Recursive hierarchy depth remains unchanged; stack-safe iterative traversal is
not established by replacing its sets.

Animation state now keeps property capture scratch and swaps it with original/
fade buffers instead of discarding a newly built vector each time. Existing slots
reuse property string capacity when track counts are stable. Logical CPU reporting
includes retained scratch. Lifecycle Event names now hold string_views of static
engine literals rather than owning strings; external C++ integrations requiring
std::string can explicitly copy them. No script/on-disk interface changed.

The animation-accounting sanitizer manual passed 1,000 warmed real Transform
read/write cycles without global-new calls, plus parent movement, self-cycle
repair and destroyed-parent detach. A separate display-free real AnimationSystem
manual passed 1,000 Play/update/Reset recapture cycles restoring initial property
values, lifecycle names, entity removal and explicit system clear. This latter
manual validates runtime behavior but does not assert the entire update loop is
allocation-free. Broad integration syntax and diff checks passed. Native Lua,
Jolt/physics, editor Play-mode snapshots and actual GPU lifecycle remain outside
these CPU animation checks. Memory coverage remains paused by request.

### Environment pass frame-allocation reduction

EnvironmentRenderer's existing 256-item draw limit and 16-contact shader limit
now use FixedDrawBuffer trivial-record arrays instead of per-draw std::vectors.
Overflow reports false without overwriting entries; existing callers already
check those limits. Sorting remains in-place and geometry/contact calculations
and traversal order are unchanged. River segment scratch retains high-water
backing between sequential contact evaluations and is released on shutdown.
Geometry signature building similarly reuses renderer-owned string capacity.
Uniform-location cache lookups now use a transparent comparator/find before
insertion instead of constructing an owning key for every try_emplace call.

A sanitizer manual passed 1,000 full bounded-list fill/sort/copy/reset cycles,
overflow preservation and the contact limit. Broad integration syntax passed.
This verifies the bounded buffer, not actual river/mesh-water contact geometry or
GL output. Source geometry/cache growth, shader setup and edited geometry rebuilds
can still allocate; segment/signature high-water growth can allocate. Water source
loading and the rest of the frame are not established allocation-free. Renderer
scratch is sequential owner-thread state, not safe for concurrent draw calls.
Memory coverage migration remains paused.

### Async mesh transfers now resume

The async model path now retains private GPU staging and a byte cursor, copying
at most 1 MiB per model attempt within remaining streaming-byte allowance before
publishing a fully copied mesh. Partial GPU bytes are reported; clear/shutdown/
failure paths cancel private stages. CPU cursor and production copy-helper GL
stub sanitizer checks plus broad integration syntax passed. Actual GPU/cancellation
runs remain unverified. GL storage allocation, metadata and skin-source operations
are still non-preemptible: see streaming-budget.md for exact boundaries. This is
streaming work; memory-coverage migration remains paused.

### Skin-source streaming follow-up

GPU skin-source static buffers now stage null-data allocation followed by bounded
resumable vertex/range/influence copies. The renderer preflights all parts before
pose writes and retains drawable meshes on transient deferral. Partial source GPU
usage and eviction/failure cleanup are handled explicitly. The real staging API's
stub-GL sanitizer manual passed exact streams, single-operation progress, strict
byte caps, partial clear/evict and injected copy failure recovery. See
streaming-budget.md for limitations: driver allocation and dynamic palette work
remain atomic; real GPU/multi-part lifecycle behavior is still unverified.

### Uncompressed texture transfer follow-up

Material textures now retain private base-level RGBA upload progress across frames
and copy bounded rows/tiles before publishing. Old resident textures remain while
replacements stage; overlapping storage is budgeted. Cancellation/failure releases
partial GL state without consuming unfinished worker futures. Production helper
stub-GL sanitizer checks and integration/source syntax passed. Compression-requested
uploads, skyboxes, mip generation and GL allocation remain atomic or unfinished;
cache-level/driver runtime verification remains outstanding. Memory coverage stays
paused while implementing these streaming changes.

### Skybox/HDR tiled transfer follow-up

Skybox faces and HDR panoramas now keep private per-face copy progress and share
the bounded texture planner. GPU staging is reported through a skybox resident
budget client and is released on reset/failure/shutdown. Ready publication waits
for all faces. The queue-full path explicitly retries rather than falling through
without a return. RGBA cube-target and RGB-float helper sanitizer tests and broad
integration syntax passed; actual GL conversion/cancellation remain unverified.

### Reproducible upload regression runner and linked Linux validation

Run `scripts/check_streaming_uploads.sh` from a Linux checkout with a C++17
compiler. It builds fresh cursor/buffer/texture manual binaries under
`.cache/streaming-upload-tests`, keeps assertions enabled, and uses ASan/UBSan
by default (`SANITIZE=0` disables them; `CXX` selects the compiler). These checks
need no display, GL context, downloaded SDK, or cached build artifacts. They test
CPU copy plans and stub-GL dispatch, not driver allocation or GPU lifetime.

A complete Linux Release **source-dependency** build with SDL display/audio
platform backends disabled completed and linked LegacyEngine, LegacyPlayer and
LegacyScriptCheck. The initial parallel build exhausted the sandbox's 4 GB RAM
while compiling editor/player entry points together; a serial retry succeeded.
The linked script checker returned 0 for a valid local/print source and 1 with a
syntax diagnostic for malformed source. This also found/fixed a mixed-allocator
string concatenation in runtime console draining (explicit append now bridges
tracked script text into the logger's standard string).

The linked editor `--smoke-test` failed at GL window creation with
`SDL_VIDEO_DRIVER=dummy`, as expected: the dummy driver provides no OpenGL.
No 120-frame editor run, GPU lifecycle, Windows/MinGW build, exported-project run,
or 100–200 MB runtime RSS proof is implied by the successful link. The player
binary correctly rejected startup as an unconfigured export template; that is
not an exported-game lifecycle test. Dependency overrides/build outputs are
local `.cache` artifacts, not vendored additions.

### Runtime package VFS and owner-thread pressure recovery

Export mounting now authenticates the manifest and extracts bootstrap project,
settings and engine files only. AssetManager resolves asset files on demand via a
shared immutable RuntimeFiles provider. The VFS maps/authenticates/decompresses
one bounded encrypted chunk at a time, handles files spanning chunk boundaries,
and renames a private staging file only after the entire file succeeds. No decoded
chunk cache survives a request. A per-package mutex bounds concurrent chunk
scratch. Materialized native files remain on disk until the last provider owner
releases them; this is not an in-RAM cache or a disk-LRU implementation.

A fixed 16-slot weak root registry supports existing renderer/physics/Luau/level
subsystems that receive only a root path. AssetManager's manifest inventory and
the dependency walker can list unmaterialized assets without extracting them.
Worker-owned AssetManager copies can explicitly retain the provider across
shutdown. Mounted refuses remount; failed bootstrap keeps ownership private and
cleans up. The staging namespace is reserved against manifest collisions.

Native source model importers may open `../` sidecars without AssetManager. Their
compatibility bridge materializes the packaged Assets dependency set before a raw
OBJ/glTF/GLB/FBX import. Engine-native model, image, audio and script assets remain
individually demand materialized. Direct virtual byte IO for third-party codecs
is not claimed. LegacyGame1 raw and LegacyGame2 zstd/LZ4 remain readable.

Budget admission failures now record fixed-size pressure requests under the
existing budget mutex. Renderer::beginFrame drains them through the resident
coordinator on the GL owner thread, constrained by the ordinary reclaim callback,
operation and elapsed-time limits. Deferred recovery carries requests to the next
frame; protected/no-progress/failing callbacks are skipped within a recovery round.
Oversized terminal requests do not trigger eviction. This provides retry headroom
for decode/staging allocations; it does not make arbitrary Jolt worker exceptions
safe or guarantee recovery when the entire active set is pinned.

Fresh ASan/UBSan manuals passed lazy cross-chunk LZ4/zstd/raw extraction,
concurrent access, complete lazy inventory, worker-held lifetime after unmount,
remount rejection, corrupt-data nonpublication and staging cleanup. The allocator
pressure manual passed worker-to-owner signaling, one-reclaim frames, protected
sets, no-progress bounds and clean logical teardown.

### Steady-state path and physics follow-up

Material/skybox asset path validation uses string views rather than temporary
filesystem paths. Portable absolute/drive-relative/parent-traversal names reject
on both platforms. Texture/HDR suffix comparison stays case-insensitive; cubemap
suffix remains case-sensitive. The manual passed 10,000 warm validation/selection
checks with zero global-new calls, including long paths. SkyboxRenderer now caches
its selection/root and only builds request keys/path vectors after selection edits;
periodic metadata polling can still allocate.

Physics retains water-patch scratch across fixed steps and uses a fixed four-entry
tire contact buffer. Stable event pairs keep their map nodes rather than rebuilding
a temporary node map each step. Sensor overlap results stream directly into pair
state, avoiding an all-hit collector allocation. Single-result raycast now narrows
the nearest accepted hit directly, avoiding the all-hit vector/sort/dedup path.
The real-Jolt manual passed 20,000 closest/filtered ray queries without Jolt
Allocate/AlignedAllocate calls and trigger enter/stay/exit/reenter/removal/reset.
New contact pairs, changed water high-water marks, all-hit query APIs and complex
Jolt scratch fallback may still allocate. No full-engine zero-allocation claim.

### Display-free exported-package check

An exported player supports `--validate-package`: it authenticates/materializes
all manifest assets and decodes the starting scene without initializing a display,
audio or GL. It prints `PACKAGE_VALIDATION_OK` plus a CPU-only RSS snapshot. This
is package integrity/startup-document validation, not gameplay, GPU-lifetime or
100–200 MB scene acceptance. Normal player startup remains unchanged.

The opt-in CMake runner builds checks with assertions active even in Release:

```sh
cmake -S . -B build -DLEGACY_BUILD_CPU_VALIDATION=ON
cmake --build build --target legacy_cpu_validation --parallel 1
```

This runs cursor, buffer/texture stub dispatch, path no-allocation, allocator
pressure, real-Jolt query/event lifecycle, lazy VFS, native export fixture and the
exported player's separate-process `--validate-package` check. Normal builds and
runtime packaging exclude these executables. The full Linux source build and
this aggregate runner passed. The tiny exported fixture reported 8,507,392 RSS
bytes during integrity validation; this is explicitly **not** representative
scene/gameplay RAM acceptance and is not presented as the 100–200 MB proof.

### Windows-GNU cross checks and remaining acceptance gaps

A local LLVM/Zig Windows-GNU cross toolchain compiled PE/COFF objects for budget,
file mapping, game export/VFS, material uploads, skybox uploads, physics and player.
The player also passed `-std=c++17 -Werror=c++20-extensions`. These checks found and
fixed a filesystem-clock `to_string` overload ambiguity (libc++ can use a wider
file-clock representation) and a C++20-only structured-binding lambda capture in
scene serialization. Windows resident-memory headers now include Windows types
before PSAPI. The allocator-pressure manual linked to a valid 918,528-byte x64 PE
executable. It was **not executed** here. This is LLVM Windows-GNU validation,
not a full GCC/MinGW editor/player link or native Windows acceptance run.

The latest complete Linux editor/player rebuild and aggregate CPU runner passed,
including concurrent *first* materialization of separate assets and the exported
player check (8,597,504 RSS bytes for the tiny CPU-only fixture). Sanitized cursor,
buffer/texture, allocator-pressure and lazy-VFS checks also passed. All generated
toolchains, binaries and fixture data stay under ignored `.cache` paths.

Unfinished acceptance/implementation must not be hidden by these results:

- Actual GL driver conversion, GPU cache/cancellation/teardown and graphical
  load/Play/unload remain unverified without an OpenGL-capable runtime.
- GL allocation/mip generation and some metadata/native-codec operations remain
  atomic. Native-path VFS materialization is synchronous on its caller; callers
  that resolve on the render thread can still stall. Raw source imports use the
  documented dependency materialization compatibility fallback.
- Whole-transition up-front reservation planning is not complete. Private decode
  ownership, budget rejection and retry do not prove an all-resource peak plan.
- Owner-thread budget-pressure recovery does not prove safe arbitrary Jolt OOM,
  particularly allocation exceptions from native worker/noexcept paths.
- Per-subsystem no-allocation checks do not prove zero allocations across an
  entire warm engine frame or complex Jolt scratch/contact churn.
- Full native MinGW build/run and representative 100–200 MB gameplay process-RAM
  proof remain outstanding. Tiny integrity-fixture RSS is not that proof.
- Memory-accounting coverage remains paused at the user's request.

### Contact-callback OOM follow-up (not general native allocator recovery)

See [physics-oom.md](physics-oom.md). Engine-owned contact callback exceptions are
contained; incomplete event/pose publication latches a fault after native jobs
finish. Queries/updates stop until an owner-thread reset. Reset reuses the native
world's initialized pools instead of allocating an overlapping replacement.
The real-Jolt fault-injection manual and its engine-side ASan/UBSan build passed
add/remove/partial-publication failures, stopped APIs, no-native-allocation reset,
50 stable-usage cycles and resume. Normal ray/event lifecycle checks also passed.

**General solver-internal OOM remains unresolved:** a disposable child probe that
denied a native 14,155,776-byte scratch allocation confirmed that catching the
exception and attempting reset aborts due to retained native locks. Finishing
that guarantee needs process isolation or a maintained exception-safe Jolt fork;
no catch-and-continue wrapper or finite emergency reserve is presented as a fix.

The subsequent scratch-admission follow-up replaces the 1 MiB native scratch
arena with a lazy, retained 16 MiB reservation before the first simulated step.
Allocator rejection there safely latches `ScratchMemory` before native Update or
gameplay callbacks; real allocator denial/reset/retry passed. This removes the
observed normal-step 14,155,776-byte fallback request in the tested configuration,
not arbitrary solver allocation risk or a proof of worst-case scratch capacity.
The existing 32 MiB Physics ceiling is unchanged.

### Maintained Jolt memory fork (supersedes the callback-only limitation above)

The runtime now uses pinned Jolt 5.3.0 plus the SHA256-verified revision-1 patch
in `patches/jolt`. Job/node pages and reusable broadphase buffers are admitted
before native update. A calculated sum of one rigid step's scratch requests
replaces the guessed 16 MiB arena and removes malloc fallback under solver locks.
Native dispatch collector allocation failures finish through normal job dependency
completion and reject publication. Synchronization OOM also faults the owner
rather than silently dropping a collider; newly created bodies are owned before
insertion so failed insertion is reclaimable.

Every native request in the tested box synchronization path (88) and first-step
admission path (5) was individually denied, then reset/retried without tracked
leaks. 200 moving warm steps requested no native heap memory. A connected
200-body CCD/large-island test used the calculated scratch bound with no heap
requests. Both collector modes survived dispatch OOM after partial contacts,
joined jobs and released native locks. See [physics-oom.md](physics-oom.md) for
the exact contract and exclusions, notably native startup/cooking and custom
extensions. This is not universal exception safety for upstream Jolt.

Source builds apply the fork even to offline source overrides and enable native
exceptions. Old SDKs are rejected by revision metadata; the producer/importer now
uses a new dependencies-v4 release, which still needs building/publishing (use
source builds until then). The 32 MiB Physics ceiling has not been raised.

Fork validation follow-up: the final serial editor/player and aggregate CPU suite
passed. ASan/UBSan also passed with the engine and all five modified native
implementation files instrumented (other dependency objects stayed release).
Six Windows GNU objects—the engine physics path and those five native files—
compiled in strict C++17 mode with exceptions enabled; this remains cross-only,
not full native MinGW linking/running. Patch replay/idempotency/source-tamper
rejection passed. No generated binaries/logs or downloaded native source were
added to the patchset.

### Unvalidated revision-2 startup/cooking cleanup

Implemented additional Jolt startup/cooker cleanup: partial worker startup is
joined, queue heads are freed on early failure, barrier counts are published
after construction, and rootless broadphase layers tolerate destruction. Engine
factory registration now has constructor-failure cleanup. Mesh splitters have
scope ownership, and hull edge/face allocation retains destructible ownership
through intermediate failures. Engine/SDK metadata now requires memory revision
2. **No tests or builds were run for these edits, at the user's request.** Prior
passing revision-1 results do not validate this follow-up. Exhaustive native
constructor/cooker exception safety remains unproven.

### Native cleanup implementation completion (still unvalidated)

Finished the supported-path source cleanup pass: native hash-table growth now
restores old ownership on allocation failure; factory registration rolls back
partial name/hash publication; rigid-body construction owns unpublished bodies
until initialization completes. Hull conflict capacity is admitted before 3D
ring merges. The 2D hull cooker prepares replacement edges/conflict lists before
unlinking the old horizon, and broadphase destruction uses an allocation-free
intrusive node traversal instead of a growable stack. Registration RTTI and mesh
cooker ownership were reviewed for the engine's object-stream-disabled,
rigid-body configuration. Failed cooks are discarded, not resumed mid-topology.

These changes are part of the unpublished memory revision 2 patch and hash
manifest. No tests/builds or platform validation were run, as requested. This
finishes the implementation pass, not proof of exception safety for arbitrary
Jolt extensions or soft-body/object-stream/debug-renderer configurations. The
SDK build/publication and other whole-engine memory work remain separate.

### Render allocation/VFS follow-up (unbuilt/untested)

Material lookup in the mesh/shadow/occluder render paths now uses worker request/
poll publication rather than synchronous resolve/stat/decrypt/parse. Packaged
materials stop polling after publication; loose-file refresh and failed/queued
requests are throttled. Debug mesh-collider wireframes import/cook on workers
with a bounded four-entry completed-entry LRU. Futures retain the provider/root.

Per-view hidden/candidate sets use retained sorted ID buffers instead of node
allocation. Instancing uses bounded retained bins (64 x 256 records) with direct
render fallback on overflow. Worker submission uses a fixed 32-slot queue and
checks admission before promise/task allocation. See `frame-allocation-vfs.md`.
No tests/builds were run, per instruction. These are specific implementation
improvements, not an exhaustive whole-engine zero-allocation/IO-stall proof;
remaining paths and ownership/copy limitations are listed in that document.

### Physics budget enforcement removed

By explicit user choice, Jolt uses its default system allocator and engine-side
physics body/contact maps and sets use standard containers. These allocations
no longer consume the Physics tag or the enforced total tracked-memory budget.
The `physics` configuration key remains accepted for compatibility but does not
limit simulation RAM; tracked totals are not total process RSS. Other systems'
budgets remain enforced. Native pool capacities remain 16,384 bodies, 65,536
body pairs and 16,384 contacts. Pre-step pool admission and bounded scratch
remain safety boundaries, but are now system allocated rather than budget gated.
Actual OS allocation failure/capacity exhaustion can still stop physics, and
native system OOM recovery is not guaranteed. No builds/tests run for this change.

### Model import / placement allocation-peak follow-up (unbuilt, untested)

Read-only model documents now have a shared immutable snapshot API, including
aliasing ownership for embedded meshes. Renderer decode caches, thumbnails,
pickers, import inspectors, model previews, foliage and attachment metadata use
these snapshots instead of deep-copying the entire vertex/weight/image DOM.
Mutation tools keep an explicit owning-copy API. Replacing the optional retained
container cache drops the old idle snapshot before decoding its replacement;
active readers continue to own theirs. Concurrent imports can still overlap.

Source-model assembly transfers large arrays/objects through move assignment,
not initializer lists which can copy payloads through const elements. The final
256 MiB serialization-size check counts output through a bounded stream buffer
instead of constructing a full dump string merely to measure it.

Editor placement reads part metadata and validates vertex counts without
building/retaining a MeshData array per part. Actual geometry validation remains
in the renderer's model decoder. The parsed snapshot is released before ECS
placement. Created entity IDs and free-slot backing are reserved before mutation;
failed placement rolls back all newly created entities in reverse order, without
allocating a hierarchy traversal during OOM cleanup. Import/placement/inspector
allocation errors now provide actionable messages instead of raw std::bad_alloc.

No budgets were raised or disabled. Large assets can still exceed Documents,
Meshes, staging or total tracked limits, and genuine system allocation failure
is possible. This reduces concrete duplicate ownership/transition peaks; it is
not a compact binary importer rewrite or proof that every model fits. No builds,
tests or reproduction of the user's model were run.

### Compact model storage and random-access members (unbuilt, untested)

#### Storage and conversion

- Imported vertices are CBOR binary strings (`vertexEncoding: f32le-p3n3uv2`),
  with eight little-endian IEEE754 float32 values per stored vertex. Static
  geometry also stores `indices` (`indexEncoding: u32le`) instead of duplicating
  each shared source vertex. Generated standalone LODs use the indexed layout.
- Skinned meshes retain expanded vertices for compatibility with the current
  skinning pipeline. Skin influences use `weightEncoding: csr-u32-f32le`: one
  u32 offset per expanded vertex plus a final offset, then u32 bone/float32 weight
  pairs. Source influence scratch is typed, not JSON. Rigid meshes have empty
  bones/weights and `rigidWeights: true`, without a per-vertex empty-array tree.
- Imported image documents carry CBOR binary `bytes`, not doubled-size hex
  strings. Legacy hex images and array-based geometry remain readable. Older
  engine versions cannot read new geometry/image payload fields.
- For nonanimated, unskinned scenes, triangles are median-partitioned along
  centroid axes and emitted as mesh parts of at most 8,192 triangles. Winding,
  material references, source node transforms and exact triangle geometry remain
  unchanged. Animated/skinned meshes are not spatially split. This uses more
  entities/draws than an unsplit mesh; original part names can repeat.

New converted models use `LEMC0001`: a 24-byte header (magic, u64 manifest byte
length, u64 member count), a u64 offset/length pair per member, a compressed CBOR
manifest, and independent compressed member documents. Members follow manifest
object-key order. Ranges must be contiguous, ordered, within the file and leave
no trailing bytes. The index permits at most 10,000 members, a 16 MiB manifest,
and 256 MiB per stored/expanded member. These are validation bounds, not promised
RAM usage. Source conversion still enforces its existing whole-document limits.

A member is an independent LEMZ0002 CBOR/Zstandard frame. A seekable bounded
file-range view prevents decompression from consuming another member. Metadata
queries load the manifest only; selecting/loading one mesh member hydrates only
that mesh, not sibling meshes or images. Runtime decode caches retain the shared
manifest plus requested members. Renderer runtime records can be created from
manifest vertex counts without hydrating geometry. Static bind-node bounds live
in the manifest and preview bounds queries can use them without a GPU upload.
Placement reads counts/part names without geometry. Full-container mesh requests
still concatenate all parts; prefer per-part requests (the normal placed-model
representation).

The LEMZ0002 codec now counts CBOR bytes and streams compression/decompression
through two 64 KiB buffers per active codec instead of full compressed and
expanded-CBOR staging vectors. Codec contexts are separately charged to Staging;
DOM/binary storage remains charged to Documents. Input windows above 8 MiB are
rejected, matching the engine writer. Frame completion/checksum, expanded-byte
count and trailing-data checks remain enforced. Legacy zlib loading retains its
whole-buffer staging path. Existing legacy bundles are not silently rewritten
into random-access models; new source conversions opt into that format.

#### Editor and command-line workflow

Single-file OBJ/GLB/glTF/FBX imports now launch the editor executable in headless
converter mode from the existing import worker. The UI stays on its asynchronous
import path. Output is a uniquely named `.lemesh`; the source and companions stay
unchanged outside the project. Directory import deliberately retains the old
verbatim source/dependency-layout behavior, without automatic conversion.
Subprocess arguments are passed as an array, never through a shell. An abnormal
converter exit is reported as an import failure instead of unwinding through the
editor's Assimp state. This does not impose an OS-wide memory cap or prevent the
OS OOM killer from affecting other processes. Converter stderr is inherited;
the import UI reports its exit code, not a captured full diagnostic transcript.
The launcher expects the executable's standard LegacyEngine[.exe] filename.

Explicit offline conversion remains available:

```sh
./LegacyEngine --convert-model /path/source.glb /path/Assets/Models/Scene.lemesh
```

This mode exits before SDL/window/renderer initialization, applies an existing
source `.import.json` import scale, embeds images/materials/animations, and writes
to an adjacent hidden staging file. Publication uses a same-filesystem hard link
so an existing destination cannot be overwritten, including a collision during
conversion. Filesystems without hard-link support fail safely rather than replace
an asset. Ordinary exceptions remove staging; a force-killed converter may leave
a hidden `.convert-*.tmp` file. `.mesh` and `.model` outputs are also supported.

References are rebased when a converted model is loaded from an Assets
subdirectory or renamed. Streamed containers/members cannot be edited in place:
reconvert the source or save a standalone editable asset. Import-scale editing
uses a `.import.json` sidecar, included in cache invalidation, so geometry is not
rewritten or lost. Legacy mutable asset behavior is retained.

#### Still unfinished

This is not yet out-of-core rendering. The converter still holds an Assimp scene
and the complete compact output document. Existing 256 MiB source/output-document,
1,500,000 expanded-vertex and 1,024-part limits remain. More compact storage does
not make arbitrary-size input fit. Runtime still expands indexed parts for its
existing CPU mesh API before GPU upload, although static upload can index again.

Static streamed geometry now uses camera **and shadow-frustum** demand before
requesting/pinning geometry. Directional cascades and point/spot shadow matrices
use the same lighting settings as shadow rendering. Uncertain bounds/matrices
fall back conservatively to requesting the model. Metadata bounds are cached in
a tracked, at-most-4,096-entry lookup. Off-demand components release mesh, shader,
texture, material and model ownership before upload admission, leaving asset paths
intact for later re-request. Protecting a streamed manifest no longer pins every
sibling mesh. Worker records contain the manifest and requested members, not
sibling metadata masquerading as resident geometry. Existing budget/eviction and
bounded upload-queue mechanisms remain in force. Static streamed geometry is not
made wholly resident just to pass the Play preloader; textures and nonstreamed
assets retain their prior preload behavior.

This is demand loading with eviction eligibility, not a guarantee that the whole
visible set fits. Explicit retained leases (including Undo/external owners) can
still pin resources. Multiple viewports can compete for the same cache. Animated
and legacy assets without trustworthy manifest bounds use their existing eager
path. Requests for the root as one combined mesh still load all its parts.

Per-chunk generated LODs/coarse-first fallback, texture mip streaming, animated
chunk partitioning, and separately streamed collision/navigation assets remain.
If demanded geometry exceeds the budget there is not yet a lower-detail fallback;
normal admission errors/deferred requests still apply. Do not disable the existing
budgets or advertise arbitrary-size/fixed-whole-process-RAM loading. No builds,
tests, conversion runs, GPU checks or memory benchmarks were performed.

### Static chunk LOD / coarse-first follow-up (unbuilt, untested)

New source conversions generate up to two LOD members per static chunk, targeting
50% and 20% of the original triangle count with meshoptimizer's 2% relative error
bound and locked borders. Each accepted level must have strictly fewer indices
than the previous accepted level. Tiny chunks, skinned/animated geometry and
chunks with no safe reduction keep their original geometry; a reduction is not
guaranteed. Work is bounded to one at-most-8,192-triangle chunk at a time (the
Assimp scene and completed output still remain resident). Unreferenced vertices
are removed from LOD output buffers. Nodes, source import-scale references,
normals and UVs are retained; no source or collider triangles are rewritten.

The manifest includes the base member's LOD paths and distance thresholds.
For eligible static streamed chunks, the renderer queues the coarsest available
LOD first. Only once it is resident does it request the distance-selected level,
including full detail for close views. The coarsest resident member stays pinned
as fallback while a finer request is pending, deferred or fails admission. A
previously resident alternative can remain visible while coarse loading starts.
Distances are measured from the transformed chunk bounds (not the shared model
origin), relative to instance scale, with thresholds of 20 and 50 units. The
ordinary upload queue still limits concurrent decode/upload work. Coarse-first
ordering is per chunk, not a guarantee that every coarse chunk finishes before
any chunk refines.

Component GPU/typed ownership follows the selected LOD, rather than accidentally
pinning the full-detail asset under its original path. Other chunk details can
be evicted when no explicit owner requires them. Off-demand components are not
rebound by the final per-frame lease reconciliation. Base asset references remain
unchanged in ECS/project data. Physics/navigation and explicit base mesh requests
continue to use original geometry. Lightmapped meshes, static occlusion-baked
meshes and Water components bypass this new selection path. The selected streamed
LOD also supplies its shadow geometry; this deliberately trades shadow detail
for residency, unlike legacy per-view LOD selection which retains full-resolution
shadow geometry.

This supersedes the earlier note that no per-chunk coarse fallback exists. It
does not provide screen-error-driven LOD, transition blending/hysteresis, global
visible-set optimization or unlimited-size import. Safe simplification may leave
a chunk without any reduced level, and even the aggregate coarsest demanded set
can exceed the budget. Texture mip streaming, animated chunking and separately
streamed collision/navigation data remain unfinished. No builds, tests, converter
runs or GPU/memory measurements were performed.

### Imported texture mip-demand follow-up (unbuilt, untested)

Explicit source conversion now cooks reduced texture levels (levels 1 through
1x1) into separate `LegacyEngineTextureMip` members. Each carries a version,
level, dimensions, `rgba8-bottom-up` encoding and CBOR binary bytes. The original
encoded image remains level zero for ordinary image previews/full-resolution
loading. The image's small manifest metadata lists its mip members. Raw-source
preview/loading does not cook LODs or texture mips; cooking is explicit in the
headless converter, including automatic single-file imports.

The offline image decoder has private stb symbols and tracked Staging allocation
callbacks. It processes one image chain at a time, box-filters using the runtime
loader's odd-dimension rules and bottom-up convention, and preserves alpha. This
matches the existing byte-space averaging policy; it is not sRGB-aware filtering,
normal-map renormalization or alpha-coverage preservation. Unsupported/uninspectable
images keep their original decoding path. Source images above the runtime's
4096x4096 bound are not cooked. Already-cooked documents remain in the output DOM;
raw reduced levels can increase conversion RAM, disk size and document-budget
pressure compared with small original JPEG/PNG files. Existing output/member and
memory limits have not been raised. A model that exceeds them still fails safely.

For cooked imported images, ordinary material requests start at mip 3 (or the
smallest available level if the image has fewer levels), or the project's coarser
quality setting. The worker reads only that independent mip member: it does not
load/decode the original image and then allocate a full-size reduction chain.
Once this texture is resident, a subsequent request refines toward the configured
texture quality. For level zero this still uses the original image decoder.
Explicit full-resolution requests skip the coarse-first policy. Legacy and
standalone images use the previous decoder path.

Mip dimensions, byte counts, levels, encoding and same-container references are
validated before upload. Existing upload slicing, GL ownership and budgets still
apply. A complete new texture replaces the old entry without allocating a new
map node. On failed refinement, a valid coarse texture from an unchanged source
is kept; changed/deleted sources still invalidate old resources. Refinement keeps
the existing short retry delay. Reduced cooked mips are copied into charged
upload staging, so the selected mip's DOM bytes and staging overlap briefly, but
not an unused full-resolution image.

This is per-material quality-level demand with coarse-first replacement, not
virtual texturing, texture tiles, partial in-place GPU mip residency or camera
screen-space-driven mip choice. Lower GPU mips are still generated from the
selected level. Full-resolution refinement can still exceed a budget and remain
coarse. Separately streamed collision/navigation assets and animated chunking
remain unfinished. No builds, tests, conversion runs or visual/memory validation
were performed.

### Model CPU/RAM admission removal (unbuilt, untested)

At the user's explicit request, mesh/model CPU RAM is now accounting-only:

- The renderer's model-cache participant still reports CPU bytes but opts out of
  the resident-cache coordinator's CPU admission calculation. Other clients do
  not get rejected solely because reported model CPU residency is large.
- Allocations tagged Meshes are no longer rejected against the configured mesh
  limit or total tracked RAM ceiling, and are excluded when admitting other
  tracked domains against that total. Current/peak bytes and blocks still count
  them; their effective reported limit is SIZE_MAX. A configured `meshes` value
  no longer restricts allocation. This tag also covers built-in geometry and
  shared mesh-domain scratch, not just imported models.
- Counter-overflow checks, allocator failure handling, ownership/lifetime rules,
  GPU budgets, bounded streaming queues and upload slicing remain intact.

This supersedes earlier claims that no model RAM budgets were removed. It does
not disable shared Documents/Staging/Textures/Physics or other domain limits;
model parsing, codec/decode scratch and uploads can still be rejected by those
shared limits. Source byte/count caps and malformed-file validation also remain.
The total usage diagnostic includes accounting-only mesh memory and may exceed
its configured admission ceiling. This is intentional, not a promise of a
whole-process RAM bound. Allocation can fail at the system level and the OS may
kill the importer/editor. No builds or tests were run.


## Uncapped runtime memory residency

All tracked allocation domains are now accounting-only, including Core, Level,
Frame, Entities, Particles, Meshes, Textures, Materials, Shaders, Scripts, Physics,
Staging and Documents. The shared CPU/GPU resident-cache coordinator no longer
rejects admissions against configured byte budgets. The standalone Luau VM
32 MiB heap ceiling, per-World 24 MiB root ceiling and 96-block root table,
128 MiB material-texture residency ceiling, 256 MiB audio-cache ceiling and
128 MiB decoded-audio ceiling have also been removed. World roots grow their
stable arena-block table dynamically; individual component addresses stay stable.

Memory tracking, ownership cleanup, native allocation-failure handling and integer
overflow checks remain. Legacy memory-budget configuration is validated but its
ceilings are ignored; old Rendering.json cache budgets are ignored. The editor
no longer offers CPU/GPU cache-budget controls and displays these domains as
uncapped rather than showing fictitious limits.

This supersedes earlier budget-enforcement descriptions in this document.
It is not unlimited physical RAM/VRAM: allocations can still fail, the OS may
terminate the process under pressure, and more idle resources may remain cached.
File-format byte/count validation, hardware constraints, generation-handle table
capacities, explicit preallocated container capacities, script execution limits,
and per-frame/concurrent streaming work limits remain. They are distinct from
aggregate memory-residency budgets. No builds or runtime measurements were made
for this change.
