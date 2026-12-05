# Runtime asset ownership policy

## Chosen lifetime policy

Use **bounded warm caching**, not unconditional immediate-last-component unload.
A component, snapshot, job capture or custom consumer retains its resolved file
assets. A cache can retain one warm reference after the last consumer releases
its copy. Pressure eviction must skip external owners and use the existing
bounded reclaim allowance. This avoids repeated decode/upload when toggling
visibility, entering Play, undoing edits or revisiting an asset.

This is a deliberate policy choice, not a claim of immediate last-consumer
unloading. The fixed ResourceCache deletes zero-reference entries when pumped;
path/model/material caches decide when to drop their warm references. A worker
release only changes reference state: it never executes GL deletion. Forced
project/context teardown invalidates lease domains before render-thread deletion;
late worker/snapshot cleanup is inert. A restored snapshot requests fresh GPU
resources after such a teardown, rather than resurrecting deleted GL names.

## Assignment boundary

Use Renderer::assignMesh, assignModel and assignMaterial for custom owner-thread
C++ consumers. Retain the corresponding owner for custom consumers that do not
store a MeshRenderer. Replacement ownership is acquired before publication.
Model assignment can publish an unresolved path with an empty mesh while decode
is pending; it does not pretend to own an unloaded resource.

Public settings fields remain source-compatible with scripting, editor widgets,
serialization and legacy loaders. They are **not observable properties**. Their
runtime owners reconcile at the next renderer synchronization, before visibility
filtering. Call refreshAssetOwnership after direct MeshRenderer edits when an
immediate owner update is needed. Do not mutate settings and capture a worker
snapshot concurrently. A snapshot made before reconciliation can retain old
resources longer, but cannot acquire ownership merely by copying a new raw name.

Reconciliation covers:

- Mesh model/material/override texture choices and lightmap selection.
- Particle texture choices even with no live particles.
- Decals before transform/activity/frustum rejection.
- Light-shaft baked-texture choice even when all shafts are disabled.
- Terrain layer material/texture and lightmap choices before visibility rejection
  and before the CDLOD branch.
- Foliage prototype geometry changes and grass texture choices even when inactive
  or no instances are placed.
- Skybox source/type/compression changes, including inactive skyboxes. Exact
  selection strings are stored only when changed; unchanged comparison does not
  allocate. Previous snapshots keep independent selections and leases.
- Spotlight cookie sources before light gathering.

A renderer that is not invoked cannot reconcile edits. Explicit bindings are the
boundary for standalone consumers; disabling an entire pass does not invalidate
otherwise valid component ownership. Project-root changes clear cache domains
before binding against new entries.

## Raw-handle audit and exclusions

MeshHandle and GLuint are renderer-local **borrows**, not ownership tokens. Do not
store them across cache invalidation without a ResourceLease. Component copies
retain the lease/shared immutable CPU revision; serializations contain paths and
settings only. Bare-handle copying cannot be intercepted without a breaking API
migration. Direct mutation of public fields is intentionally not promised to
perform immediate retention.

File-backed mesh/model/material/texture resources are covered by the lease and
immutable revision caches. Foliage bundles are shared derived geometry pinned by
prototypes. Skybox program/VAO/texture versions are cache-owned and leased.

Pass-global effect programs, generated particle sprites, cookie atlases, terrain
chunk/CDLOD/depth meshes, framebuffers, transform-feedback and instance buffers
remain single renderer-owned derived resources. Their raw names are used within
the renderer/context lifetime, not transferred into snapshot/job ownership.
They are rebuilt from settings/source assets and destroyed by subsystem shutdown.
Do not adopt the same GL name in two different owning caches. Generated assets do
not need a component reference counter simply because a draw reads them.

Normal pressure eviction must not mutate retained immutable model/material
revisions or referenced foliage bundles. Explicit project/revision clear may
invalidate derived foliage geometry; snapshots are not archives of externally
edited source files.

## Verification

Integration syntax checks pass for the edited renderer/editor/player paths.
The manual stub-GL ASan/UBSan exercise passes independent worker captures,
snapshot/restore, late teardown, auxiliary component owners and exact skybox
selection changes. It checks 1,000 unchanged selection reconciliations without
new allocations and that editing the live source cannot delete the snapshot's
resource. No automated test target was added. Real-GPU execution, full platform
builds and process-RAM measurements are not established by these checks.
