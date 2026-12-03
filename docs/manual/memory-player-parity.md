# Memory and standalone parity manual verification

No automated tests or test targets added/run. Completed:
- Editor and player C++ syntax checks passed.
- Physics syntax check against pinned Jolt 5.3.0 headers passed, including the
  1 MiB TempAllocatorImplWithMallocFallback API.
- memory-storage.cpp: empty pool bytes=72; 1024 x 1 KiB payload pool and snapshot
  both reported 1061016 bytes. Counts capacities rather than only live sizes.
- memory-history.cpp: after 40 changes in a 20,000-Transform scene, retained tracked
  storage=33984720 bytes (baseline included); 10 undo steps and redo succeeded.
- diff whitespace checks passed.

Not verified: actual before/after process RSS in the user's project, solver stress
behavior, desktop player decorations and the reported specific extra-height case.

Runtime parity fixes: standalone now updates generated vehicle wheel meshes after
physics, resolves hierarchy after camera tracking and resynchronizes collider poses
at the same late-frame point as editor Play. These correct demonstrable missing
runtime updates, not a proven fix for every export transform mismatch. Serialization
format and navigation heightOffset semantics are unchanged. Need an affected scene,
object and before/after transforms to reproduce other discrepancies.

Desktop walkthrough:
1. Same project/viewport/driver: record idle/Play/Stop RSS and expanded Profiler
   categories before and after; distinguish GPU estimates from CPU RAM. Repeat
   edits and undo/redo; verify bounded history preserves recent changes. Nested
   payload-heavy scenes may exceed the shallow pool-based budget.
2. Stress a physics-heavy scene; verify fallback instead of scratch exhaustion.
3. Export with an updated LegacyPlayer template. Compare parented cameras, tracked
   targets, bone attachments and vehicle wheel positions frame-for-frame with Play.
   Compare local AND world poses, nav heightOffset, collider centers and script
   changes. Do not compensate by adding arbitrary export height offsets.
4. Linux GNOME/XWayland: native minimize/maximize/close. Pure Wayland needs libdecor
   or compositor-provided decorations; SDL_VIDEO_DRIVER override remains respected.
