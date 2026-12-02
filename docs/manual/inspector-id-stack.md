# Particle Inspector ID-stack regression — manual walkthrough

Cause: `drawParticleSettings` pushed an ID for each field inside its group loop,
but only popped the group tree. ImGui's tree pop consumed a field ID instead,
leaving both field/group scopes on the Inspector stack. The fix pairs each
field's PushID with PopID before popping the group tree.

The preserved `inspector-id-stack.cpp` walkthrough draws the actual particle
controls for three frames and prints stack depth before and after them. It is
manually linked, not a CMake/CTest target. No automated tests were added/run.

Observed before fix:
```
Frame 0 ID stack before=1 after=41 delta=40
Frame 1 ID stack before=1 after=41 delta=40
Frame 2 ID stack before=1 after=41 delta=40
```
Observed after fix:
```
Frame 0 ID stack before=1 after=1 delta=0
Frame 1 ID stack before=1 after=1 delta=0
Frame 2 ID stack before=1 after=1 delta=0
```
No Missing PopID messages appeared in the fixed walkthrough output. The manual
build uses NDEBUG and ImGui recovery, matching a nonasserting release-style run;
a separate existing value-context popup assertion prevents this broad particle
walkthrough from running with every internal ImGui assertion enabled. This does
not affect the before/after stack-depth observation, but is not a claim that all
Inspector assertion cases have been audited.

Reproduction build: compile the walkthrough with the core ImGui sources,
`src/assets/texture_preview.cpp` (upstream stb_image header), existing native
scripting/Luau/SDL/glad/JSON/zlib/zstd libraries, section garbage collection and the
normal editor include directories. Generated libraries and scratch logs remain
outside tracked source.

Desktop follow-up: select a particle object, expand/collapse every group, toggle
sprite-sheet mode, switch selection and scroll the Inspector. Verify no repeated
Missing PopID logs, stable field IDs/context actions and normal Undo/Redo behavior.
