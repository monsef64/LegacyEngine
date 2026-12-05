# Frame allocations and render-thread VFS implementation follow-up

This change is implementation work only. **No tests or builds were run**, as
requested. It is not a whole-engine zero-allocation or latency proof.

## Material loading

`MaterialAssetCache::request` is a nonblocking owner-thread request/poll API.
Workers perform native path resolution, package materialization/authentication,
filesystem metadata queries, JSON parsing and material construction. Jobs own an
AssetManager copy, retaining the mounted provider and its private paths/keys.
Only the owner publishes completed immutable material values; workers never
capture the cache, renderer or ECS.

The ordinary mesh material path, shadow material path and opaque-occluder
classification use this request API instead of synchronous `get`. Cold materials
use the existing visual default until ready. Unknown materials cannot be baked
occluders or cast an opaque shadow while their transparency is unknown. Refresh
keeps the prior valid value until replacement completes. Packaged materials are
immutable and do not schedule periodic metadata polling after loading. Loose
project materials retain a 250ms worker refresh cadence. Submission rejection
and failed loads are throttled rather than retried for every object/view.

The cache remains bounded to 1024 entries. Pending or externally leased entries
are not evicted; saturation defers a cold request. Root/cache clear drops pending
publication handles without waiting for workers. Already submitted workers can
finish against their retained provider; their results are no longer published.
The synchronous acquire/get API remains for explicit tooling/load workflows.

## Debug collider geometry

`Renderer::drawCollider` no longer resolves/imports/simplifies a missing mesh on
the render thread. It submits a CPU-only job retaining the AssetManager and
polls a future. Pending wireframes are omitted; actual physics is unchanged.
The four-entry cache now evicts least-recently-used completed entries, not all
entries at once, and does not evict in-flight requests. Failed cooking is cached
as an empty completed result until eviction/root or model-cache invalidation,
avoiding per-frame retry storms. Warm lookups compare existing key strings
without constructing an owning path key for each draw.

## Reusable per-view data

- Hidden geometry and BVH candidate IDs use `FrameIdSet`: append, sort/deduplicate
  once, then binary-search. Clearing retains contiguous backing capacity instead
  of freeing/allocating unordered-set nodes every view. Backing storage is tagged
  Frame. It grows at high-water membership changes; it is not a fixed zero-byte
  arena. Root/model-cache invalidation releases the retained ID buffers.
- Opaque instancing uses up to 64 retained bins, at most 256 records per bin.
  Lookup keys borrow strings only for the comparison; retained bins own their
  material strings. Warm views reuse record capacity. Full bins or a full active
  bin table fall back to direct drawing, preserving objects instead of dropping
  them. ECS renderer references are refreshed for the current view and nulled
  after consumption. Root/model-cache clear releases the bins.
- The worker submission queue is a fixed 32-slot ring, replacing deque slab
  turnover. Full/stopping admission is checked before promise/task allocation.
  Futures, task captures and decode payloads still allocate for admitted jobs;
  this change does not claim allocation-free job submission.

## Remaining allocation/VFS scope

These changes remove specific recurring render allocations and direct cold VFS
calls; they do not finish an exhaustive whole-engine audit. MaterialProperties
copies/overrides and some draw packets still own strings. Scripting, simulation,
audio, particles, terrain/foliage/editor tools and other cache users require
separate path-by-path review. Some tooling APIs intentionally resolve synchronously.
Hot-reload polling still submits occasional worker jobs for mutable loose files.
High-water scene changes may grow reusable vectors. Above-capacity active sets
can still churn bounded caches. GPU driver allocation/compilation/upload latency
is not covered by CPU scheduling.

The package's raw-source compatibility bridge can still materialize packaged
Assets for importer sidecars; these render requests now run it on a worker, but
the bridge's global serialization, extraction volume and native temporary-file
lifetime remain separate work. A global whole-frame allocation/IO instrumentation
result is not claimed, and memory-accounting coverage remains paused.
