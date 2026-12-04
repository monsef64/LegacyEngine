# CDLOD terrain renderer — design and verification

## Design

Complete C++17/OpenGL3.3 implementation: `src/terrain/cdlod.hpp` and
`src/terrain/cdlod.cpp`. GLSL330 shader strings are included in the source so the
standalone renderer has no extra shader-file deployment requirement. It accepts
CPU uint16 samples for a normalized GL_R16 heightmap, a 2^n+1 resolution, rectangular
XZ extents, min/max elevation and a power-of-two patch grid (default16). CPU samples
are necessary to compute per-node height ranges without GPU readback. The renderer
owns/uploads the texture using GL_NEAREST/CLAMP_TO_EDGE.

- Flat reserved quadtree: sample-space x/z/size/LOD, min/max height and child indices.
- One static uint16 grid VBO/EBO/VAO per LOD, shared by all selected patches of that
  LOD. CPU instance lists and GPU instance capacities are reserved at load.
- One camera-relative frustum extraction per view/terrain, subtree AABB rejection,
  squared AABB-distance comparisons to precomputed geometric thresholds, recursive
  refinement of all four quadrants for disjoint coverage (no quadrant masks).
- One orphan+subdata upload and one indexed instanced draw per nonempty LOD.
- One std140 UBO update per terrain/view with relative matrices, local camera,
  terrain constants, normal matrix, lighting and frustum planes. Instance payload
  is vec2 normalized offset, normalized scale and morph-end distance (16 bytes).
- CPU normal matrix avoids an inverse per vertex. Six vertex texture fetches:
  fine/coarse center heights, plus four neighbours for central-difference normals.
  Border derivative spacing is one sample; interiors use two sample distances.
- Morph end distances match the adjacent parent's subdivision threshold. Odd grid
  vertices slide to the next even lattice; endpoint heights interpolate explicitly
  instead of stepping across rounded intermediate heightmap texels. Root morph is
  disabled. All instance positions are power-of-two aligned.
- Visible pass: depth write/test, backface culling (including mirrored transforms),
  no blending; cheap Lambert plus height colors. The integration restores GL state.
- Optional ring of four GL_TIME_ELAPSED queries, nonblocking result polling and no
  nesting when another elapsed-time query is active. Profiler exposes enable flags
  and aggregate last-view tested/culled/visible/instance/draw/GPU-time counters.

## Integration and compatibility

The visible Terrain pass uses CDLOD by default. Profiler > CDLOD terrain can toggle
legacy rendering for comparison and optional GPU queries. Existing terrain heights,
sculpting, serialization, foliage and physics data are retained. Shape revisions
rebuild the uint16 texture/tree; painting alone does not rebuild height resources.
Replacing a terrain's data identity creates a separate resource entry; unused
entries expire after120 terrain views. Project switches/renderer shutdown free
entries and GL resources. Each terrain uses one draw per nonempty level, not one
per chunk. Multiple terrains own independent trees/grids/heightmaps.

As explicitly requested, the new visible material is height-based color, not the
old four-layer painted/PBR/lightmap material. Layer data remain saved and the legacy
comparison path still displays them. Existing full-resolution shadow-mesh and
triangle-collision paths remain for compatibility; they are not CDLOD optimized.
Normal driver/API setup and uploads can allocate internally; the zero-allocation
target applies to application-side steady-state selection and CDLOD draw staging,
not the entire engine, initial load, sculpt rebuilds, timers in the driver or legacy
shadow preparation.

The standalone API expects a truly camera-relative view-projection. The current
engine adapter rebases its existing float VP (`VP * translation(camera)`), which
cannot recover precision already lost upstream. End-to-end double-precision world
coordinates/camera construction are not introduced. Nonuniform terrain transforms
use local selection distance (conservative quality tiers, not exact world distance).
The flat tree supports up to8193 samples per axis with a node-capacity guard; grid
cells max128 (uint16 indices). The runtime does not stream height tiles.

## Observed manual verification

No automated tests/targets were added/run. `docs/manual/cdlod.cpp` exercises the
actual selector without a display: 129x129 map, 85 nodes, all node min/max bounds
checked against samples, full-view selected area=1, near/far LOD change, root
subtree rejection, invalid resolution rejection. Global operator-new counting saw
zero allocations over100 steady-state selections. C++ syntax checks cover editor,
player, renderer and new CDLOD source. These checks do not validate GLSL linkage,
crack-free visuals, timer behavior or GPU execution.

Pending desktop verification: compile/link GLSL on Linux/MinGW OpenGL3.3 drivers;
flat/rugged maps and mixed-LOD seams under moving cameras; border heights/normals;
rotated/mirrored/nonuniform terrain; sculpt/Undo/Play rollback; multiple terrains;
shadows/collision compatibility and full exported-player launch. No GPU timings or
FPS improvement are claimed yet.

## Remaining bottlenecks

Vertex height fetches and repeated grid vertices across patches; CPU tree traversal
and refitting/re-uploading an entire edited heightmap; coarse patches still execute
a fixed grid; driver buffer orphaning; multiple independent terrain resources;
full-resolution compatibility shadow/collision generation; no out-of-core terrain
streaming, horizon occlusion or shared GPU texture atlas. Visual seam validation is
mandatory before treating this as production-proven CDLOD.
