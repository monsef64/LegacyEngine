# Original source-model loading and Atomic Theme

No automated tests or test targets were added/run. The manual runner compiles the
actual importer, document reader, geometry/material/animation loader and export
closure without a display. Local Assimp 5.4.3 was built with OBJ/GLTF/FBX only.

Observed checks:
- Original OBJ copied byte-for-byte, with its MTL companion and no converted files.
- In-memory triangle geometry (3 vertices), source-relative virtual material and
  export closure retaining both OBJ and MTL passed.
- Saving a virtual source material was rejected rather than overwriting the OBJ.
- Assimp upstream box.fbx: 36 decoded vertices.
- Assimp animation_with_skeleton.fbx: 6336 vertices, 1 animation; animation loader
  resolved the nested source virtual clip and skeleton at duration 0.833333 seconds.
- Textured GLB: 36 vertices; virtual embedded PNG read 2433 bytes.
- Textured glTF with external companions: 36 vertices; virtual PNG read 22051 bytes.
- Editor/player syntax checks passed before final documentation changes.

The FBX/glTF fixture files are taken from the existing Assimp checkout under .cache,
not copied into the repository. Source data are decoded into the existing runtime
representation only in memory; no persistent converted or hidden model cache is
written. Legacy converted assets remain supported. Virtual members still use names
like #Mesh_0.mesh; those names do not represent physical converted files.

Desktop checks remain pending: import/drop/instantiate each source type, inspect
materials/skeleton deformation, standalone clip/material overrides, save/reload,
rename/duplicate, prefabs, Undo/Redo, Play rollback, full export/mount/render, and
reference-image comparison for Atomic Theme under Editor Settings. File companions
must remain within the imported layout; cross-directory external references and
collisions should report errors instead of silently replacing unrelated files.

Original model subassets are read-only. Model-level scale uses a settings-only
.import.json sidecar; instance Transform scale remains independent. Source loading can be slower and use more transient RAM
than a preconverted binary asset. This change does not promise lower RAM usage.

FBX-enabled SDK v3 producer builds and relocated editor/player links passed on
Linux, UCRT64 and MINGW64: https://github.com/monsef64/LegacyEngine/actions/runs/47351368838 .
Published package digests are pinned in cmake/dependency-packages.json.

One-flag v3 public downloads, SHA256 verification, configuration and legacy_json
compilation subsequently passed on Linux, UCRT64 and MINGW64:
https://github.com/monsef64/LegacyEngine/actions/runs/47353469880 .


## Settings-only model scale

Manual source-scale check passed: apply scale=2 to the original OBJ, decode the
same virtual geometry at twice its coordinates, verify original bytes unchanged,
verify export closure includes the .import.json sidecar, remove it and decode at
scale=1 again. No converted model files were created. Editor/player syntax and
whitespace checks passed. Desktop checks remain pending for Inspector updates,
animated scaling, collider fitting, move/duplicate and undo/Play rollback.
