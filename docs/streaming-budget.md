# Shared streaming admission

`Streaming::shared()` is an owner-thread scheduler allowance separate from resident
memory accounting. Its configurable `limits` default to **8 MiB, 8 operations and
2 ms of synchronous admitted work per application/loading frame**. The existing
`ResourceBudget::Coordinator::beginFrame()` resets it; Renderer::beginFrame is the
normal application entry point. Cache/pass beginFrame functions must not reset it.

`Streaming::Work` reserves conservative transfer/publication bytes before work
starts and measures its synchronous duration on scope exit, including exceptions.
A failed reservation throws the allocation-free ResourceBudget::Deferred signal.
Draw loops use the nonthrowing constructor and skip pending work. Failed admitted
work still consumes its reservation; otherwise retry loops could defeat the cap.
No growing per-frame scheduling queue is introduced.

The admitted bytes are work estimates, **not memory reservations or disk bytes**.
Resident-cache limits, fixed ownership capacity and worker staging limits remain
independent. Worker decode time is not charged as render-thread time.

## Connected paths

| Work | Estimate / deferred behavior |
| --- | --- |
| Material/effect textures | RGBA mip-chain bytes; keep decoded PendingResource, no worker waits or synchronous pool-full fallback |
| Model publication | Runtime CPU records/skin sources + vertex upload; keep pending result and retry |
| Skybox | Actual decoded byte/float pixel transfer size; retain decoded result, poll worker readiness, no synchronous fallback |
| Audio clip publication | PCM bytes; bounded four-entry PendingResource queue with asynchronous decode; silence/retry without Stop/Finish |
| Audio stream first use | Existing 64 KiB stream-opening allowance; retry before marking stream checked |
| Terrain chunks/depth | Conservative full chunk vertex/position bytes before generation/upload; skip until admitted |
| CDLOD rebuild | Height input/conversion bytes plus conservative 1 MiB grid allowance; skip before conversion/build |
| Foliage bundle import | Existing maximum two-million-vertex bound for recursive tree imports, or twelve grass vertices; retry without permanent failure marking |
| Cache reclaim | Shared operation/time admission as well as the existing eight-callback cap |

Texture callers' legacy waitForReady arguments no longer permit waiting on worker
futures or locally decoding when the pool is full. Model request's compatibility
wait hint only pumps ready results. Existing loading screens must advance frames
and poll readiness. Newly introduced runtime references may temporarily use the
existing fallback/missing-resource behavior instead of blocking the application.
Skybox requests likewise return not-ready until publication succeeds.

## Atomic work and limitations

This is **cooperative admission, not a hard realtime deadline**. GL uploads, shader
compilation inside a build, recursive foliage import and a terrain build cannot
be interrupted. Once measured work reaches the time allowance, later work is
rejected. Nested admitted reclaim time can be conservatively charged both to the
callback and its enclosing publication. This can reduce throughput but does not
allow extra work through.

One operation larger than the byte allowance may start only when no other
operation has been admitted that frame. It runs alone with an explicit
`oversizedBytes` counter, preventing valid large resources from being deferred
forever solely because they exceed the nominal byte quota. Their existing resident
limits still apply. This means the nominal byte quota is not a hard maximum for
an indivisible asset. Strict byte ceilings require resumable/chunked GPU uploads;
strict time ceilings additionally require splitting CPU build work.

Foliage's worst-case reservation deliberately overcharges small tree imports;
CDLOD's grid reservation is an estimate, not exact driver accounting. The pending
queues are bounded per subsystem, not by a unified decoded-staging-byte pool.
There is no priority/round-robin fairness guarantee between constantly competing
subsystems. Metadata checks, worker submission costs, ordinary animation/skinning,
instance-buffer updates, physics, level deserialization and explicit bulk
teardown are not globally time-sliced by this scheduler. Package chunk streaming
and CPU resource-cache pumping retain their separate bounds.

Consequently **strict engine-wide byte/time streaming is not complete**: resumable
large operations, centralized staging-byte admission and scheduling fairness are
remaining work. Do not equate this admission scheduler with a hard frame-time,
whole-engine memory or process-RSS guarantee.

## Diagnostics and manual verification

The low-memory profiler panel shows used operations, charged MiB, synchronous
elapsed time, deferrals, configured allowance and oversized bytes. The existing
reclaim callback counters remain visible too.

The manually invoked ASan/UBSan bounded-reclaim exercise passes 1,000 cycles of
byte/operation/time rejection, oversized operation isolation, next-frame retry,
zero-allowance behavior, failed-work charging and retained move-only payloads.
Successful admission cycles allocate no global-new memory. Broad integration
syntax checks pass. No automated test target was added or run. This is not a
real-GPU hitch, audio continuity or loading-screen visual verification.

## Shared image staging follow-up

Texture/effect MaterialTextureCache instances and skybox workers now share a
`Staging` tag ceiling (default 64 MiB, also subject to the 96 MiB aggregate tracked
limit). This is a byte reservation, not merely a queue-length cap. Movable
StagingReservation owners acquire before known large input/output allocations and
release on exception, cancellation, upload/publication or pending-result deletion.
A retained pending result keeps its reservation across publication deferral.

Material textures reserve encoded-file storage plus full RGBA output and the
largest simultaneous downsample image. Embedded image reads conservatively
reserve the existing 32 MiB member bound. Filtering reservations remain conservative
until the final payload is destroyed even after its pixel buffer shrinks. Skybox
jobs reserve encoded storage and known pixel overlap: two HDR float images during
copy, or all six cubemap outputs plus one decoder output. The six faces must still
match their validated size. Reservations are acquired before those buffers.

A single job whose own required overlapping reservations cannot fit the staging
ceiling is a terminal size error, not a transient deferral. This prevents an asset
from retrying forever solely because its input+output can never fit. Otherwise,
contention with other jobs/resident tracked memory defers decoding. A 4096 image
or maximum cubemap/HDR may need a larger configured staging/aggregate limit or a
smaller source: default low-memory settings do not promise every format maximum
can coexist. Original source files are not resized or rewritten.

A worker admission exception consumes its future without producing a payload.
PendingResource now exposes that state so image callers erase and requeue rather
than repeatedly calling get() on an invalid future. Publication deferral still
keeps successful decoded data. Material-cache staging failures suppress new
submissions for the rest of that cache frame to reduce requeue churn.

**Coverage limits:** these are known application image-buffer reservations, not
an interception of STB internal inflate/scanline/workspace allocations, embedded
container/parser buffers or allocator overhead. Model/audio/JSON/animation worker
staging is not yet migrated to this shared ceiling. Normal worker submission,
metadata and exception paths can allocate. No engine-wide hard staging or RSS
guarantee is claimed. Priority/fairness and resumable uploads remain open.

The manual staging ASan/UBSan exercise passed cross-worker pressure, terminal
oversize classification, 1,000 reservation moves, pending-result retention,
consumed-exception detection, abandoned-task cleanup and clean block accounting.
Integration syntax checks passed for the edited image paths. Real image/GL visual
and peak-memory runs are not established by this reservation-only exercise.

## Runtime PCM staging follow-up

AudioSystem asynchronous clip requests now use DecodedAudioClip: a movable PCM
vector accompanied by a StagingReservation declared before the vector so normal
payload destruction frees PCM before releasing its reservation. Runtime worker
jobs call decodeStagedAudioClip; ready results retain the reservation through
publication backpressure and release it when handed into the admitted resident
cache. Worker staging exceptions consume their future and are erased before a
later request requeues, rather than becoming repeated invalid-future errors.

The staged decoder requires a known positive decoded frame count, validates it
against the existing 128 MiB decode bound, reserves stereo float PCM bytes against
the shared Staging/aggregate ceilings, and reserves vector output before decoding.
Reads cannot append beyond the admitted frame count. An unreliable/unknown length
is rejected by this staged path rather than growing unboundedly. Long clips retain
the existing streamed-audio path. Miniaudio's internal workspace, file I/O, vector
allocator overhead and streamed-window memory are not included in this PCM-output
reservation. No exact total decoder-RAM guarantee is implied.

The legacy decodeAudioClip vector-returning API remains unchanged for explicit
callers. Runtime and level-preload jobs now use the staged path described here and
below. Model/animation/JSON staging remains open.

A manual real-WAV miniaudio ASan/UBSan exercise passed sample-for-sample comparison
with the legacy decoder, known-length output reservation, 1,000 retained-result
reads with stable PCM backing, shared staging-pressure deferral, consumed-future
detection and clean reservation/block accounting. The real null-device cache/mix
manual was rebuilt and passed too. These are not full device-audibility, MP3,
unknown-length or exported-game validation.


## Level-preload PCM ownership and retries

LevelSystem::prepare now decodes short audio through the staged decoder. Each
Transition retains its audio reservations in a field declared before its PCM map,
so destruction releases PCM before the reservations. Guards are inserted before
publishing each decoded vector into the map; partial-publication exceptions also
keep correct destruction order. Transition movement keeps the existing buffers
and reservations, and moving its PCM map into the audio consumer does not
prematurely release the guards. The transition keeps them until publication scope
exit; audio resident-budget admission still occurs in publishPreloaded.

The decoder receives the same preparation job's already-retained PCM count. A
combined PCM working set larger than the configured staging/aggregate ceiling
throws a terminal size error before the next PCM allocation, instead of deferring
against its own retained buffers forever. Existing long-clip streaming and audio
format/source-size limits remain unchanged. A large level may require streamed
assets or explicitly larger budgets; default settings do not guarantee that every
previously admitted 256 MiB preload set fits.

LevelSystem::poll distinguishes transient ResourceBudget::Deferred from terminal
errors. It preserves a successfully prepared transition if renderer publication
defers. If the worker produced no transition, it schedules a new preparation at
most once every 25 ms, leaving the current World untouched and preserving the
original 120-second deadline. A full worker queue postpones that retry rather than
spinning. Cancel/root change clears retry state. A retry of an ordinary level
request rereads and revalidates the level file; it is not a byte snapshot of the
first request. Partial failed worker preparation is destroyed before retrying.

Startup/Play's isolated preload loop retains its scene input in shared immutable
storage and reuses it for 25 ms worker/staging retries. It continues event handling,
frame admission, cancellation and the original timeout. Retrying preparation
repeats CPU work: it is not yet a resumable parse/decode pipeline. Shared immutable
input plus a worker copy can temporarily overlap; those scene bytes are not part
of PCM staging coverage.

Prepared PCM also occupies staging space while GPU images are being warmed. The
combined working set must fit, or publication can remain deferred until the
existing timeout. There is not yet a general cross-subsystem working-set planner
or fairness guarantee. These changes therefore do not establish arbitrary-scene
forward progress under an insufficient budget.

The expanded real-WAV ASan/UBSan manual passed transition movement, PCM map handoff
with reservation retention and cumulative same-job size rejection, in addition to
the earlier runtime PCM checks. Broad editor/player/level source syntax checks
passed. Full level preparation retry, cancellation, audio-device continuity and
exported-game runs remain unverified.

## Animation publication and accounting follow-up

AnimationSystem's ready runtime clip publications now take Streaming::Work tickets
for their estimated incoming CPU bytes. The ticket covers resident admission,
publication and reporting. On frame/reclaim deferral the existing decoded pending
clip remains available and the animation command remains queued. This is a
publication allowance, not pre-decode staging admission.

publishPreloaded remains an explicit bulk clip-bank handoff and does not consume
one frame ticket per entry. Applying a runtime gate partway through this existing
consuming API would discard or partially publish the remaining clip bank. Moving
that API under strict frame limits needs a retained transactional publication
state machine; no such guarantee is claimed by this change.

Animation memory reporting no longer allocates a temporary std::set for skeleton
deduplication on each update/report. A 64-entry stack pointer table handles the
usual working set. When it fills, a scan of preceding cached/state clips preserves
exact deduplication without allocation or silent under/over-counting. The overflow
path can cost quadratic traversal time; it is not a constant-time frame guarantee.
The new memoryBytes accessor exposes the same existing logical resident estimate,
not process RSS or complete allocator attribution.

The manual ASan/UBSan animation-accounting exercise passed 1,000 reports without
global-new calls, 70 distinct skeletons shared across 96 entries (including
duplicates beyond the fast table), exact totals, bulk handoff without exhausting
frame tickets, and clear/detach accounting. Broad integration syntax passed.
Runtime animation command/fade rendering and decoder staging remain unverified/
unfinished; property capture, command requeue and pose vectors can still allocate.

## Compressed JSON/CBOR byte-buffer follow-up

readCompressedMesh (legacy zlib and current Zstandard/CBOR envelopes) now measures
the remaining compressed stream before allocating. It rejects empty/oversized
input before reading it into a vector, rather than constructing an unbounded
iterator vector and checking afterward. Built-in asset callers use seekable files
or string streams; non-seekable streams now fail explicitly instead of being
consumed without an upfront bound. A size/content change during the measured read
is rejected. This is not a transactional file snapshot against same-size writes.

Both packed input and expanded CBOR buffers now use StagingAllocator, which charges
their actual requested backing allocations to the shared Staging/aggregate budget.
There is no duplicate logical StagingReservation around these same byte buffers.
The known packed+expanded working set is checked before allocation: an impossible
own-job set is terminal; temporary contention throws ResourceBudget::Deferred.
Allocation failure after successful admission releases the charge and throws
bad_alloc. The returned JSON DOM does not retain the temporary byte buffers.

Model and animation pending-resource paths now distinguish a consumed worker
future with no result from an intact decoded result deferred at publication. They
erase the former so a subsequent request can requeue; they retain the latter.
Level preparation already has the corresponding retry/backoff handling. Other
explicit synchronous/offline callers can receive Deferred and must handle it at
their operation boundary; this change does not make every importer asynchronous.

The existing asset format size limits remain, but actual read admission is also
subject to the configured shared staging ceiling. A previously accepted large
compressed document may require a larger budget or smaller source. File formats
are unchanged; zlib and Zstandard envelopes remain readable when admitted.

This covers temporary **byte buffers only**. The returned nlohmann JSON DOM,
simdjson tape/padded input, zlib/Zstandard internal workspace, source-importer
allocations, decoded model geometry and animation/skeleton payloads are not thereby
fully staged or arena-backed. Thus model/animation/JSON memory coverage remains
partial, not complete engine-wide staging or process-RAM enforcement.

The manual real zlib/Zstandard/CBOR ASan/UBSan exercise passed successful decode
equivalence, shared-pressure deferral, combined-size rejection before allocation,
bounded encoded-size rejection, corrupt-input cleanup and clean tracking/block
counts. Broad editor/player/renderer/level/animation syntax checks and independent
json_io.cpp warning/syntax checks passed. Full runtime model/animation retry,
legacy exported-game runs and non-seekable adapter support remain unverified or
unsupported as stated above. No automated test target was added or run.

## Live ticket timing and model-attempt fairness

Streaming Work now times the union of nested owner-thread scopes. Previously an
outer publication plus inner reclaim could count the same wall time twice, while
an admission inside an unfinished outer scope could ignore time already spent in
that scope. Budget availability and stats snapshots now include live outer-scope
time; only closing the last nested scope commits that interval. Idle time outside
work scopes is excluded. Stats returns a value snapshot. The injectable clock is
for deterministic checks; production uses steady_clock. This remains sequential
owner-thread accounting, not a worker timer or a thread-safe/preemptive scheduler.
A frame reset during an active scope starts its elapsed interval at the reset.

The deterministic sanitizer manual streaming-time passed nested union timing,
expiry within an active scope, deferred ticket accounting, exceptional scope exit,
idle exclusion, frame reset and 1,000 stable cycles. The existing bounded-reclaim
sanitizer manual passed again with no-allocation pressured admissions. Byte and
operation charging still counts each ticket separately, and one first oversized
atomic work item is still permitted: strict chunking is NOT completed here.

Renderer model publication now searches ready pending results after the last
attempted key with wraparound. A deferred attempt advances this cursor too, so a
lexically first large/pressured result no longer monopolizes every application
frame. Nonready results are skipped with at most one scan of the pending map.
One attempt per frame remains. Cursors reset with explicit pending-cache clears.
This supplies model-queue attempt fairness, not guaranteed admission/progress or
cross-subsystem scheduling. The reusable queue helper's sanitizer manual passed
3,000 deferred rotations plus erased-cursor/nonready/empty/repopulated cases;
actual GL publication under pressure remains unverified.

## Async model CPU preparation

Async model workers now prepare optional indexed geometry and source bounds/radius
before returning StreamedModel. The render-thread publication path consumes that
immutable preparation instead of running a dedup hash and full vertex bounds scan
inside its upload ticket. Worker document maps and optional cached source DOM are
released before indexing so they need not overlap indexing scratch. Synchronous
createMesh callers retain the same behavior through the shared preparation helper;
animated meshes still retain expanded layout for transform feedback.

GPU admission now uses the selected indexed vertex/index bytes instead of always
charging expanded input size. Prepared index/vertex backing is retained with the
pending worker result across deferral, then released after successful upload.
This is CPU-work relocation, NOT chunked GL upload: glBufferData allocation/copy,
GL state setup and metadata publication are still atomic on the owner thread.
Other explicit synchronous createMesh calls still perform their CPU preparation
on the caller thread. Working-set growth can still reject at existing limits.

The CPU mesh ASan/UBSan manual passed known indexed/expanded byte counts, index
counts, bounds/radius and animated no-indexing preservation, with clean ownership.
Broad integration syntax passed. No real GL upload or driver timing was verified.

## Resumable async model buffer transfers

Async model completion now allocates private vertex/index GL storage with null
initial data, then resumes glBufferSubData ranges across application frames. A
copy is at most 1 MiB and at most the shared remaining byte allowance, and never
crosses the vertex/index boundary. UploadProgress does not use the oversized-first
escape hatch. One admission ticket covers setup, one bounded copy and final
publication; a second setup ticket must not prevent progress at operations=1.
The existing one-model-attempt/frame and round-robin selection remain in effect.

The GL 3.3 COPY_WRITE_BUFFER target updates index data without modifying another
VAO's element binding. It is unbound after the copy. GL error leaves the progress
offset uncommitted; terminal failure cancels the private upload. A full copied
mesh is transferred into modelMeshes only after both streams complete. Metadata/
skin-source publication still follows the existing completion path, not an atomic
transaction covering every record/map/source insertion.

Partial GPU staging has its own renderer-owned map and contributes full allocated
bytes to modelBudgetUsage. It is not exposed as a ready model or included in the
ordinary evictable model map. CPU worker output and prepared indices remain alive
until copying completes. Cache clear/revision reset and shutdown destroy partial
meshes before discarding their CPU futures; failure cancels its own partial mesh.
Successful transfer removes the private map entry without releasing its mesh.
Deferred GL ownership deletion still follows the existing bounded deletion pump.

This bounds submitted copy bytes, NOT driver execution time or GL storage
allocation. glBufferData(NULL), VAO setup, metadata publication, skin-source
uploads, synchronous/editor createMesh paths and other resources remain atomic.
A driver call can exceed the cooperative time budget. Pending GPU stages can
reduce headroom; allocator/native pressure recovery is not thereby complete.

The chunked-upload CPU sanitizer manual passed strict frame-byte limits (including
a ceiling below the quantum), exact reconstruction across vertex/index boundaries,
resume and failed-copy noncommit. The buffer-upload sanitizer manual uses the
actual production GL copy helper through fake GL dispatch with CPU-backed buffers;
it passed exact contents/offsets, target unbinding, GL failure noncommit and
operations=1 progress. Broad integration syntax passed. These are not real GPU
checks or runtime proof of renderer cancellation/driver-OOM behavior; no such
claim is made.

## Resumable GPU skin-source buffers

Static skin-source vertex/range/influence copies now use retained per-source
cursors and the bounded GL copy helper. Source setup allocates three null-data
buffers and a weight texture, then defers; later attempts copy one bounded range.
Vertex/range completion defers before starting influences. This allows progress
with operations=1, rather than consuming a setup ticket on every retry. Sources
are ready only when all three streams complete; CPU prepared data stays live until
then. GL allocation remains atomic and dynamic palette/transform-feedback work is
not converted into a resumable pipeline by this change.

Renderer preflights every part's source before any transform feedback for that
actor, keeping its previously drawable mesh and pose on Deferred rather than
reporting a fatal load error or clearing its mesh. It does not commit throttle
state until actual pose evaluation completes. Source preparation can advance on
multiple viewport attempts, but all copies share global byte/time/operation
admission. This is not cross-actor round-robin scheduling or a fairness guarantee.

Partially allocated source GPU bytes are reported immediately; pendingGpuBytes
excludes those already allocated so it doesn't request the same GPU backing twice.
Eviction now removes partial GPU state together with the prepared CPU entry.
Allocation has a local GL cleanup guard; copy failure deletes the partial GPU
source, retains prepared CPU data for retry, and leaves no committed skipped byte
range. Evict/clear/shutdown release partial and complete sources. The palette
texture-buffer size check remains enforced separately after preparation.

The skin-upload ASan/UBSan manual exercises the real staging API through CPU-backed
fake GL dispatch. It passed exact contents for all three streams, operations=1,
strict 64 KiB frame allowance, setup/pending GPU accounting, completed eviction,
partial clear, injected GL copy failure cleanup, CPU preservation/reallocation and
partial-source trim. Broad integration syntax passed. Actual GPU driver/context
behavior, allocation-OOM injection, multi-part pose continuity and full runtime
unload remain unverified; these stub checks are not presented as GPU proof.

## Resumable material texture copies

Material textures allocate private level-zero storage, then resume RGBA row/tile
copies on later cache attempts. Compression-requested textures also take this
path: advertised BC3 uses block-aligned driver-compression tiles, and unsupported
formats fall back to the ordinary RGBA tile planner. To avoid driver-specific
partial-edge block restrictions, BC3 is only selected for base dimensions divisible
by four; other dimensions retain RGBA8. Normal/data maps remain uncompressed.

TextureCopyRegion groups full rows when possible and splits a row horizontally
when the byte allowance is narrower than a row. Regions never split an RGBA pixel,
never exceed 1 MiB/shared remaining bytes, and do not invoke oversized admission.
A nonzero byte ceiling smaller than one pixel rejects terminally. Setup consumes
one operation and defers; later copies use one operation, supporting operations=1.
The old resident texture stays available while a replacement copies; publication
retires it only after replacement ownership is acquired. Their overlap must fit
resident budget. Mip generation/filter setup/storage queries still happen atomically
on the final attempt; GL allocation and driver work are not preemptible.

Pending results own partial raw texture IDs until ownership-cache adoption. Their
conservative full-mip bytes count in the texture client's usage during staging.
The CPU staging reservation/pixels survive until the last base-level copy.
Clear/project/quality reset, discardUnrequested and terminal failure cancel partial
GL objects and return the usage. PendingResource::retained provides nonblocking
owner-thread inspection without consuming an unfinished CPU future. GL copy errors
do not advance offsets; allocation/mip errors reject instead of publishing an
incomplete texture. Cancellation assumes the cache is cleared on its GL owner
thread before context teardown, matching its existing contract.

The texture-upload ASan/UBSan manual uses production planning/copy helpers with
stub GL. It passed exact 257-wide RGBA contents for both 20-byte split-row and
128-KiB grouped-row allowances, operations=1, injected copy failure/noncommit and
subpixel ceiling rejection. Broad integration plus explicit texture-source syntax
passed. Cache-level hot reload/replacement/discard, driver compression, mip OOM and
actual GL lifecycle are not thereby verified; no real GPU claim is made. Skybox
and compression-requested transfers now have resumable paths as described below.

## Skybox faces and HDR panorama transfers

SkyboxRenderer now stages private null-data storage, then resumes one bounded
face/panorama region per preparation attempt. Cube RGBA pixels and panorama RGB
floats share the tiled planner with explicit pixel sizes/GL targets; pixels are
never split. Cubemap completion resets its cursor for the next face; no texture
is exposed ready until all faces finish and ownership is adopted. Setup defers
before copy to support operations=1. GL allocation/sampler setup remain atomic;
HDR GPU storage stays RGB9_E5 (4 bytes/pixel), distinct from 12-byte CPU transfer.

A skybox resident-budget client now reports allocated private/ready texture bytes.
Clear, request change, shutdown and terminal failure release private state and
report zero. Staging decode guards stay live across all copies. Deferral restores
active texture unit zero. Successful completion moves dependencies/stamp only
once. The worker-queue-full path now explicitly returns false and resets check
cadence for retry; no missing return or readiness based only on empty error text.

The texture helper sanitizer manual now covers cube-face target selection and
RGB-float panorama data, in addition to RGBA split/grouped rows, exact odd-width
contents, single-operation admission and injected copy failure/noncommit. Planner
and copy inputs are checked for shape/pixel/range consistency before GL calls.
Broad integration syntax passed. Renderer-level source-switch/clear, actual GPU
HDR conversion, sampler state and budget-pressure lifecycle are still unverified.
These changes do not eliminate atomic GL allocation/metadata/driver stalls.
Memory coverage stays paused.


## BC3 base-level copy follow-up

Compression-requested material uploads no longer use the oversized atomic data
transfer path. A padded 64-byte RGBA-block cursor plans 4x4-aligned horizontal
splits or grouped block rows, with a strict 1 MiB/shared-remaining-byte ceiling.
Edge blocks are charged conservatively. A ceiling below 64 bytes rejects a BC
request explicitly. Source rows retain full-image stride; the copy helper saves
and restores unpack row length, alignment and skip state, including after GL
errors. Failed copies do not commit progress. Unsupported BC3 falls back to
ordinary resumable RGBA uploads. Replacement retains the old resident until the
new texture is complete. GL storage allocation, compression of each submitted
tile, final mip generation and metadata adoption remain atomic operations.

The sanitizer runner covers exact odd-width pixel results through the aligned
planner, 64/130/128-KiB allowances, injected failure/noncommit and unpack-state
restoration. Production BC selection conservatively requires dimensions divisible
by four. This is stub-dispatch proof, not proof of compressed driver storage or
visual equivalence on hardware.
