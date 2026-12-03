# High-effort Zstandard assets: manual verification

No automated tests or test targets added/run.

- Built the native ManualWalkthrough and manually executed it: existing native
  scripting, tags/prefab and typed-slot walkthrough outputs succeeded with compressed
  prefab/material writes. This is not a desktop rendering verification.
- zstd-assets.cpp roundtripped seven supported extension paths through the actual
  writer and reader. Each had LEMZ0002 magic and preserved the document exactly.
- A deliberately repetitive 160052-byte JSON document occupied 112 bytes per asset
  in the probe. This synthetic ratio is not representative of production meshes.
- Legacy plain JSON roundtrip succeeded; a modified checksum was rejected.
- Editor/player and export implementation C++ syntax checks passed.
- Diff whitespace checks passed.

Follow up on desktop: import OBJ/glTF/GLB with animations/materials, open virtual
subassets, edit/save/reopen, terrain sculpt/save, prefabs and Animator graph edits,
Undo/Redo and Play rollback. Export/mount/play an actual game with all asset types.
Measure import duration/peak RAM and steady-state RSS on representative projects.
Do not infer runtime RAM savings from on-disk compression ratios. Standard source
formats retain their own codecs and all exported payloads are Zstd-chunked.
