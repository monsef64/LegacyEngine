#include "project/project_document.hpp"
#include "project/project_io.hpp"
#include "terrain/terrain_tools.hpp"
#include <cassert>
#include <cmath>

int main() {
    Terrain terrain;
    terrain.data = Terrains::makeData();
    auto& data = *terrain.data;
    const auto originalTopRight = Terrains::point(data, data.resolution - 1, 0);
    const auto originalBottomRight = Terrains::point(data, data.resolution - 1, data.resolution - 1);
    const auto originalBottomLeft = Terrains::point(data, 0, data.resolution - 1);

    // One corner moves independently. Its displacement is linear on both
    // adjacent boundaries; the other three corners do not move.
    Terrains::moveCorner(terrain, 0, -8.f, -6.f);
    assert(data.corners[0].x == -8.f && data.corners[0].z == -6.f);
    const auto topMid = Terrains::point(data, (data.resolution - 1) / 2, 0);
    const auto leftMid = Terrains::point(data, 0, (data.resolution - 1) / 2);
    assert(std::abs(topMid.x - 60.f) < 1e-4f && std::abs(topMid.z + 3.f) < 1e-4f);
    assert(std::abs(leftMid.x + 4.f) < 1e-4f && std::abs(leftMid.z - 61.f) < 1e-4f);
    assert(Terrains::point(data, data.resolution - 1, 0).x == originalTopRight.x);
    assert(Terrains::point(data, data.resolution - 1, data.resolution - 1).x ==
           originalBottomRight.x);
    assert(Terrains::point(data, 0, data.resolution - 1).z == originalBottomLeft.z);
    assert(Terrains::validCornerOffsets(data, data.corners));

    // Sculpting, picking, and sampling all work in the newly extended strip.
    const auto corner = Terrains::point(data, 0, 0);
    Terrains::brush(terrain, corner, 0, 2.f, 2.f, .5f, 0.f, 0, .5f);
    assert(data.heights.front() > 0.f);
    assert(std::abs(Terrains::height(data, corner.x, corner.z) - data.heights.front()) < 1e-4f);
    Vec3 hit{};
    assert(Terrains::intersect(data, {corner.x, 100.f, corner.z}, {0.f, -1.f, 0.f}, hit));
    assert(std::abs(hit.x - corner.x) < 1e-4f && std::abs(hit.z - corner.z) < 1e-4f);
    assert(std::abs(hit.y - data.heights.front()) < 1e-3f);

    const auto serialized = Terrains::document(data);
    const auto roundTrip = Terrains::parse(serialized);
    assert(roundTrip->corners == data.corners);
    assert(Terrains::validCornerOffsets(*roundTrip, roundTrip->corners));

    // Migrate the previous uniform-edge format without changing its footprint.
    auto old = serialized;
    old["version"] = 2;
    old.erase("corners");
    old["edges"] = Json::array({2.f, 3.f, 4.f, 5.f});
    const auto migrated = Terrains::parse(old);
    assert(migrated->corners[0].x == -5.f && migrated->corners[0].z == -2.f);
    assert(migrated->corners[1].x == 3.f && migrated->corners[1].z == -2.f);
    assert(migrated->corners[2].x == 3.f && migrated->corners[2].z == 4.f);
    assert(migrated->corners[3].x == -5.f && migrated->corners[3].z == 4.f);

    // Terrain tool settings are part of the main JSON project and of its dirty
    // state, but they remain absent from ordinary level/prefab encodes.
    ProjectIO::Meshes meshes{};
    Terrains::EditorSettings settings;
    settings.tool = 3;
    settings.brushShape = 12;
    settings.radius = 24.5f;
    settings.foliageRandom = 987654321u;
    settings.terrainAsset = "Terrain/Island.terrain";
    settings.heightmap = "Heightmaps/Island.png";
    World world;
    const auto encoded = ProjectIO::encode(world, "", OrbitCamera{}, meshes, {}, &settings);
    const auto projectJson = parseJson(encoded);
    assert(projectJson.at("version") == 36);
    assert(projectJson.contains("terrainEditorSettings"));
    ProjectIO::Loaded loaded;
    ProjectIO::decode(encoded, loaded, meshes);
    assert(loaded.terrainEditorSettings == settings);
    assert(!parseJson(ProjectIO::encode(world, "", OrbitCamera{}, meshes))
                .contains("terrainEditorSettings"));

    const auto baseline = projectContentState(world, "", OrbitCamera{}, settings);
    settings.radius += 1.f;
    assert(projectContentState(world, "", OrbitCamera{}, settings) != baseline);
    settings.foliageRandom = 0;
    assert(sanitizeEditorSettings(settings).foliageRandom == 1);
}
