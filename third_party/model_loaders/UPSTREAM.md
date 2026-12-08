# Model loaders

Vendored from raylib commit `9b3515d90a1cce5ae89ed3dec0262d9ad67b6734`, `src/external`.
Headers retain upstream copyright and license notices.
OBJ: tinyobj_loader_c; Model3D: m3d; MagicaVoxel: vox_loader.
No raylib rendering dependency is used.

The OBJ header instead uses upstream syoyo/tinyobjloader-c commit `0f8ea84a0da616790b476912e1ccc641f36b463e`
for its reentrant file-reader callback (no process-wide chdir).

Local vox_loader change: widened mesh indices from unsigned short to unsigned int
to prevent wrapping above 65535 vertices; added an optional mesh-growth check
hook used by the engine to enforce its existing generated geometry count limit. Engine wrapper validates chunk bounds
and supports one voxel model; scene-graph/multi-model composition is not inferred.
Default palette constants follow ephtracy/voxel-model's VOX file specification.

Local formatting: trailing whitespace removed from tinyobj_loader_c and vox_loader.
