# Runtime optimization work — stage 1

Implemented in this stage:

- WAV/MP3 clips longer than 10 seconds use a per-voice decoder and bounded 4096
  stereo-frame decode window. Preloading skips their full PCM allocation.
- Short clips keep the shared PCM cache. Under its existing 256 MiB ceiling,
  inactive clips are evicted before rejecting an allocation; active voices are
  protected. This is audio-only eviction, not a unified resource manager.
- Static GPU meshes deduplicate bit-identical position/normal/UV attributes and
  use 32-bit index buffers when total vertex+index storage is smaller. Triangle
  order, hard normals and UV seams are preserved. Ordinary, instanced and shadow
  draws use the index buffer. Destruction/cache clearing frees both buffers, and
  memory statistics include index bytes.
- Animated source meshes and synchronous bounds-loader fallback meshes retain
  the expanded layout required by the existing GPU skinning path. Line geometry
  remains unchanged. CPU physics/asset geometry is not indexed by this stage.

No source model is converted on disk. No automated tests/targets were added/run.

## Observed display-free manual walkthrough

`runtime-memory.cpp` generates a 12-second stereo WAV under .cache and exercises
actual clip decoding and the null-output mixer. Results:

- Full PCM: 4,608,000 bytes; fixed stream implementation: 33,352 bytes, excluding
  miniaudio's internal decoder allocations. This is not a measured process-RSS
  reduction and does not include compressed decoder/file buffers.
- Samples match full decoding across window boundaries, random forward/backward
  seeks, the last frame, and return to frame zero.
- Mixer pitch=.5, pause/resume/stop passed without populating the full PCM cache.
- Box geometry: 36 expanded vertices -> 24 unique vertices + 36 indices. Every
  reconstructed attribute matches the original; CPU triangle order is unchanged.
- Editor, player, renderer and level-system C++ syntax checks passed.

## Remaining work from the requested optimization list

Compact typed model/animation storage replacing retained JSON; GPU block-compressed
textures; coordinated resource budgets/eviction; delta-based Undo; animation
update throttling; hierarchical scene visibility. Indexed CPU/skinned geometry
and additional GPU vertex-cache/overdraw reordering are also not implemented.

Audio decode still runs on the main-thread mixer, not a background producer ring;
large MP3 seek/duration scans and first-open latency need desktop profiling. Voice
count remains bounded to 128. Audio preview continues using the existing full
clip decode. Desktop checks are pending for MP3 playback, long-track loops,
multiple voices, level transitions, full exports, and GPU rendering/shadows/
instancing on Linux and Windows. No FPS/RAM improvement is claimed without those
measurements. GPU compression must preserve normal-map/alpha semantics, and
animation throttling must not skip gameplay tracks or Bone Attachments.

## Stage 2 — optional BC3 and typed Bone Attachments

Project > Rendering Settings now offers **GPU texture compression (BC3)**,
defaulting off for existing and new projects. Rendering.json version 9 stores the
setting, with backward reading of versions 1–8. Changes use editor history and
are disabled during Play. Exported players load the same project setting.

Color textures request BC3 only if explicitly present in the driver's advertised
compressed-format list; otherwise RGBA8 remains the fallback. Normal maps use a
separate uncompressed cache key, including terrain normals. Full-resolution
lightmaps/data/previews stay uncompressed. Each mip's actual compressed byte size
is queried for GPU memory accounting. Source image/model bytes remain unchanged;
there is no persistent converted texture cache. Compression is lossy and happens
at initial driver upload, potentially increasing loading time. Cache admission
still uses a conservative uncompressed estimate; the driver-dependent GPU upload
and quality comparison require desktop verification.

Bone Attachment caches now retain typed SkeletonPose matrices/keys and node names,
not full model JSON, geometry, weights or embedded image hex. Submeshes sharing an
owner reuse the same typed skeleton. Existing revision/project invalidation remains.
The renderer/general model loader still retain JSON: this is a targeted reduction,
not completion of the requested compact-model-data rewrite.

Manual FBX check: all 21 node transforms matched the previous JSON evaluator at
start, midpoint and end, within absolute 0.001 + relative 0.00001 float tolerance.
The typed evaluator is the existing renderer evaluator, preserving FBX residual
bind matrices. Node names remain available to the Bone selector. Editor/player/
renderer/material-texture C++ syntax passed. BC3 GL behavior has not been exercised
on a desktop GPU in this sandbox. No automated tests were added/run.

Remaining: general compact model data, coordinated budgets, delta Undo, animation
throttling and hierarchical visibility, plus desktop checks for both stages.

## Stage 3 — transform-only Undo deltas

EditorHistory now keeps one full baseline and stores only old Transform values
for a transform-only gesture. It drops the redundant full signature from delta
entries and regenerates it when restoring. Entity ID/generation sets, Transform
presence and all other tracked scene signatures must match before taking the delta
path; otherwise the old full snapshot fallback is retained. Parent.previous or
other component changes intentionally trigger the fallback. All Transform fields,
including static state, are copied as values. Gizmo batching and selected entities
are preserved. Filesystem action callbacks remain ordered as before.

The current baseline and staging/restore still deep-copy a World. This reduces
retained history memory; it is not a zero-copy or command-only Undo architecture.
Non-transform component/structural actions still retain full snapshots. Existing
64-entry and 32 MiB stack limits apply, now counting delta vector capacities.

Display-free manual source: history-deltas.cpp. Observed with 1001 entities:

- Initial history storage: 895024 bytes.
- After 20 transform commits: 896524 bytes.
- Estimate for 21 equivalent full snapshots: 18795504 bytes.
- Twenty undos and redos restored exact position values.
- Mixed component-addition, scale, parent/child creation, asset callbacks and
  undo-then-new-edit branching passed.

Figures use the existing storageBytes accounting (pool/signature/vector storage),
not process RSS or a complete accounting of component-owned heap allocations.
No automated tests/targets were added/run. Desktop multi-object gestures, Undo
limits, terrain workflows and Play rollback still need interactive checks.

## Stage 4 — compact general model runtime

Supersedes earlier "general compact model data pending" notes. Renderer model
records now use RuntimeModel with typed scales, vertex counts, references, LODs,
bone matrices and SkeletonPose key arrays. Render-time animation and LOD selection
no longer read model JSON. Worker-local document maps die after preparation; the
single retained container cache is explicitly released without invalidating active
immutable readers. Embedded image decoding and animation clip loading release it
as well. Full source/legacy documents remain available transiently for tools,
imports, physics and serialization; load-time DOM construction is not eliminated.
No converted source assets or persistent converted caches are produced.

GPU skinning now consumes typed metadata and explicitly prepared streams. It no
longer depends on JSON fallback preparation in the frame loop. Bounds queries use
the same worker/runtime upload path, avoiding another persistent document cache.
AnimationClip retains a shared typed SkeletonPose, and interrupted crossfades use
its local sampler. Model revision/project changes still clear renderer records,
GPU input streams and cloned outputs together. Bone Attachments remain typed.
Profiler categories now include skin staging CPU arrays and skin-input GPU buffers;
these were previously absent from model memory totals, so totals are not directly
comparable to earlier builds.

Display-free manual `compact-models.cpp` observed:

| Source | Expanded vertices | Typed records | Retained metadata bytes | Original serialized loading JSON bytes |
|---|---:|---:|---:|---:|
| box.fbx | 36 | 2 | 1876 | 3803 |
| animation_with_skeleton.fbx | 6336 | 2 | 10945 | 1713349 |
| BoxTextured.glb | 36 | 2 | 889 | 8058 |
| BoxTextured.gltf | 36 | 2 | 1221 | 47660 |

Metadata includes typed skeleton allocations but excludes geometry/skin upload
arrays and GPU memory. Serialized JSON is not DOM allocation size or process RSS.
The probe checks part/vertex counts, skin stream lengths, bone counts, scale/LOD
metadata and typed poses against the prior JSON evaluator (bind and sampled clips).
It drops all its document maps/cache and evaluates typed poses again successfully.
Original-source scale/bytes/export and typed animation/texture probes also passed.
No automated tests/targets were added/run. Desktop skinning, crossfade interruption,
LOD rendering, legacy asset scenes, reimport and full exported playback remain
pending. Remaining optimization areas: coordinated budgets, non-transform delta
Undo, animation throttling and hierarchical visibility.

## Stage 5 — unified resident-cache budgets

Shared coordinator added in core/resource_budget.hpp. Main-thread-only RAII clients
register/deregister usage and eviction callbacks; worker jobs never touch it.
Admissions check aggregate CPU/GPU limits, request reclamation from least-recently
active other clients, skip pinned/no-progress clients and reject unsatisfied
requests. Requesters safely trim their own idle entries before retrying without
reentrant iterator invalidation. Reports replace total usage rather than adding
it, preventing double charging for repeated reports. GPU deletes remain on the
GL-owning thread; no-context callbacks decline GPU eviction.

Integrated clients: renderer model metadata/skin staging/GPU buffers and clones,
each material texture cache, audio PCM/voices/decode windows, animation clip caches
and loaded state track/skeleton storage. Shared skeletons within an AnimationSystem
are counted once. Renderer model protection expands source/settings/part closure;
an '@' in a filename does not identify a clone by itself. Under pressure unused
model groups retire together, with skin input buffers and output palette caches.
Active/paused audio voices protect PCM. Loaded animation states protect their clip
cache entries. Preload publication performs admission as well.

Rendering settings version 10 persists CPU/GPU MiB limits (64–8192, default512/512),
reads versions1–9 with defaults, and integrates editor history/Play disable/player
load. Profiler displays shared usage/limits. Existing per-cache safety caps remain.
Lowering limits does not immediately sweep; future admissions apply pressure.

Display-free `resource-budgets.cpp` manually verified simultaneous CPU/GPU pressure,
pinned-client rejection, real AudioSystem PCM eviction under model-client pressure,
real active-voice protection, and RAII detachment returning reported totals to zero.
Editor/player/renderer and texture C++ syntax checks passed. No automated tests or
targets added/run. Desktop checks are pending for GL deletion/reload, complete level
preload/export, project switching, budget Undo/Redo and undersized active scenes.

Scope: resident cache admission, not process/VRAM hard caps or worker staging
reservations. Decode peaks, pending futures, allocator/driver overhead and unrelated
resources remain outside it. Animation per-frame captured values are accounted on
report, not individually reserved before every vector growth. This is intentionally
not advertised as an exact allocator or an OOM-prevention guarantee. GPU admission
is conservative; local safety caps can reject before shared limits are reached.
Remaining independent work: animation throttling, hierarchical visibility and
non-transform Undo deltas, plus desktop verification of all optimization stages.

## Stage 6 — opt-in visual animation throttling

Renderer clone meshes now carry small runtime-only scheduling state. The pure
policy in animation/pose_throttle.hpp holds distant poses for 33/66 ms at 30/80
world-unit tiers; near models remain full-rate. Distance subtracts the scaled
conservative mesh radius. The setting defaults off, persists in Rendering.json
version11 (versions1–10 remain readable), integrates history and disables editing
during Play. No new source-model files or serialized component runtime state.

Only GPU pose sampling/skinning is skipped. AnimationSystem gameplay tracks,
clocks, transitions, fades and events are unchanged. All child mesh parts of an
aggregate update together in one clone operation. First use, nearer-camera rate,
clip/instance/events/commands, rewind and crossfade completion refresh immediately.
Crossfades and frozen fade poses always update. Bone Attachment source ancestry
and editor/prefab views are exempt. Existing GPU skinning output caching still
avoids redundant uploads for identical poses. Shadows use the held geometry.
No interpolation or offscreen-only throttling was introduced. Enabling Scene and
Game together can force full-rate updates through the Scene view.

Manual `pose-throttle.cpp` passed: distance tiers, interval boundaries, exemption,
near-camera refresh, crossfade/completion, event/clip/restart changes, pending
commands, frozen poses, rewind and backward wall-clock handling. It exercises the
actual policy used by Renderer; it does not prove GPU visuals or gameplay behavior
end to end. No automated tests/targets were added/run. Interactive checks remain
pending for clips/events, animation stop/reset, multiple cameras, Bone Attachments,
culling bounds/shadows and exported player. Profiler last-view pose counters aid
manual inspection; no FPS/RAM improvement is claimed without desktop measurement.

## Stage 7 — hierarchical visibility and non-transform Undo

**Visibility:** SceneBvh retains median-split groups (up to eight items per leaf),
refits moving/animated bounds, rebuilds on membership/order changes and after 120
moving updates. The main mesh path queries world-space sphere-enclosing AABBs with
a conservative epsilon, then uses the original sphere predicate at surviving
leaves. Unknown/nonfinite bounds bypass rejection. Result membership uses entity
index+generation; the original ECS draw iteration order and material/transparent
sorting remain unchanged. Scene/project model-cache invalidation clears hierarchy
state. Terrain/effects/shadow/occlusion and selected-camera preview paths retain
their existing culling. There is still an O(n) bounds/refit pass and mesh iteration;
this is not elimination of every scene traversal.

Manual `scene-bvh.cpp`: 5000 random spheres, 130 camera/refit cases, deletion,
insertion, periodic rebuild and empty-tree query matched brute-force sphere results
exactly. Leaf checks 48700 vs649999 brute-force checks. Not a desktop timing claim.

**Undo:** World now supports value-only sparse entity snapshots and applying them
to staged Worlds. Signatures include entity IDs/generations. EditorHistory uses
changed-entity component bundles for non-transform edits, including perform()
actions; transform-only values remain the smaller fast path. Generations and free
slot metadata are captured completely. Sparse patches retain all components for
changed slots through the existing type-erased pool copy path, not serialized JSON.
Dense edits retain full snapshots if cheaper. The current baseline and staging
still deep-copy Worlds, and signature detection covers the same tracked scene
properties as before plus entity identity; this does not add dirty tracking for
arbitrary unknown component values. Existing shared component payload behavior is
unchanged. The 64-entry /32MiB-per-stack ceiling counts patches and index vectors.

Extended `history-deltas.cpp` passed 20 collider edits, component add/remove,
delete/reuse-generation round trips and perform() callbacks, in addition to prior
transform/hierarchy/assets/branching checks. Component baseline899236 bytes;
20-edit retained987536 bytes. Storage accounting is not process RSS or complete
component-owned heap accounting. Slot reconstruction matches World snapshot
metadata semantics (including the existing generation-only alive() predicate).
No automated tests/targets were added/run.

Desktop checks remain for geometry/culling parity, moving skinned bounds,
terrain/prefab/hierarchy Undo, multi-selection, cache/Play rollback and full export.
The requested optimization areas now have implementations, with the documented
scope limits; end-to-end correctness/performance measurement is still pending.
