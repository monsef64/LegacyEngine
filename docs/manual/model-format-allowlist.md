# OBJ/GLB/glTF-only model sources

Removed Half-Life-specific IO handling, companion detection/redirection, duration
adjustments, import properties, picker entry and documentation. CMake forces MDL
and MD2 OFF even in old caches; only OBJ and GLTF importers remain enabled. GLTF
covers both glTF JSON and GLB. Existing converted engine mesh/animation containers
remain readable; removal does not delete user assets.

Manual verification (no automated tests or test targets):
- Actual allowlist linked from model_import.cpp with section GC: accepted 6/6
  OBJ/GLB/glTF case variants, rejected 6/6 MDL/MD2/FBX/Blend/internal mesh inputs.
- Model importer and editor syntax checks passed.
- Assimp configure output listed only OBJ/glTF enabled and MDL/MD2 disabled.
- Desktop import previews remain unverified.

Precompiled dependencies are rebuilt as an immutable v2 package so normal binary
builds also drop legacy importer code, rather than merely hiding its UI entry.

SDK v2 publication and relocated editor/player linking passed on Linux, UCRT64
and MINGW64: https://github.com/monsef64/LegacyEngine/actions/runs/47152787839 .
The consumer now selects the published v2 archives with pinned release digests.
