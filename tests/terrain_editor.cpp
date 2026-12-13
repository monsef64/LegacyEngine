#include "project/project_document.hpp"
#include "project/project_io.hpp"
#include "terrain/terrain_placement.hpp"
#include "terrain/terrain_tools.hpp"
#include "terrain/tree_prefabs.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <thread>

int main() {
    // Corner clicks add diagonal neighbors; edge-center clicks add on their
    // selected side. Every addition is a fresh, flat 128 m tile with default data.
    World tileWorld;
    const Entity tileSource = tileWorld.create();
    Transform tileSourcePose;
    tileSourcePose.position = {14.f, 3.f, -9.f};
    tileSourcePose.rotation = axisAngle({0, 1, 0}, radians(27.f));
    tileWorld.add(tileSource, tileSourcePose);
    tileWorld.add(tileSource, Terrain{});
    auto& tileSourceData = *tileWorld.get<Terrain>(tileSource).data;
    constexpr int tileLast = 128;
    for (int z = 0; z <= tileLast; ++z) {
        for (int x = 0; x <= tileLast; ++x) {
            tileSourceData.heights[z * (tileLast + 1) + x] = .1f * x + .2f * z;
        }
    }
    Terrains::invalidate(tileSourceData);
    const std::array<Terrains::TileHandle, 8> tileHandles{
        Terrains::TileHandle::TopLeft,
        Terrains::TileHandle::TopRight,
        Terrains::TileHandle::BottomRight,
        Terrains::TileHandle::BottomLeft,
        Terrains::TileHandle::Top,
        Terrains::TileHandle::Right,
        Terrains::TileHandle::Bottom,
        Terrains::TileHandle::Left};
    const std::array<Terrains::TileAttachment, 8> expectedAttachments{{
        {0, 0, 128.f, 128.f},
        {128, 0, 0.f, 128.f},
        {128, 128, 0.f, 0.f},
        {0, 128, 128.f, 0.f},
        {64, 0, 64.f, 128.f},
        {128, 64, 0.f, 64.f},
        {64, 128, 64.f, 0.f},
        {0, 64, 128.f, 64.f}}};
    for (std::size_t i = 0; i < tileHandles.size(); ++i) {
        const auto handle = tileHandles[i];
        const auto attachment = Terrains::tileAttachment(handle, tileLast, 128.f);
        const auto& expectedAttachment = expectedAttachments[i];
        assert(attachment.sourceX == expectedAttachment.sourceX &&
               attachment.sourceZ == expectedAttachment.sourceZ &&
               attachment.tileX == expectedAttachment.tileX &&
               attachment.tileZ == expectedAttachment.tileZ);
        const auto sourceLocal =
            Terrains::point(tileSourceData, attachment.sourceX, attachment.sourceZ);
        const auto expectedWorld = tileSourcePose.position +
                                   rotateVector(tileSourcePose.rotation,
                                                sourceLocal * tileSourcePose.scale);
        const Entity added = Terrains::addAdjacentTile(tileWorld, tileSource, handle);
        assert(tileWorld.alive(added) && added != tileSource);
        assert(tileWorld.get<ObjectName>(added).value == "Terrain");
        const auto& addedTerrain = tileWorld.get<Terrain>(added);
        const auto& addedData = *addedTerrain.data;
        assert(addedData.size == 128.f && addedData.resolution == 129);
        assert(std::all_of(addedData.heights.begin(),
                           addedData.heights.end(),
                           [](float value) { return value == 0.f; }));
        assert(addedData.grass.empty() && addedData.trees.empty());
        assert(addedData.layers[0].texture.empty() && addedData.layers[0].tiling == 8.f);
        const auto& addedPose = tileWorld.get<Transform>(added);
        assert(addedPose.rotation == tileSourcePose.rotation &&
               addedPose.scale == (Vec3{1.f, 1.f, 1.f}));
        const auto actualWorld = addedPose.position +
                                 rotateVector(addedPose.rotation,
                                              Vec3{attachment.tileX, 0, attachment.tileZ} *
                                                  addedPose.scale);
        assert(std::abs(expectedWorld.x - actualWorld.x) < 1e-4f &&
               std::abs(expectedWorld.y - actualWorld.y) < 1e-4f &&
               std::abs(expectedWorld.z - actualWorld.z) < 1e-4f);
    }
    syncHierarchySelection(tileWorld, tileSource);
    EditorHistory tileHistory(tileWorld, tileSource);
    const Entity undoTile =
        Terrains::addAdjacentTile(tileWorld, tileSource, Terrains::TileHandle::Right);
    syncHierarchySelection(tileWorld, undoTile);
    tileHistory.commit(tileWorld, undoTile);
    Entity tileSelection = undoTile;
    assert(tileHistory.undo(tileWorld, tileSelection));
    assert(tileSelection == tileSource && !tileWorld.alive(undoTile));
    assert(tileHistory.redo(tileWorld, tileSelection));
    assert(tileSelection == undoTile && tileWorld.alive(tileSelection) &&
           tileWorld.has<Terrain>(tileSelection));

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

    // A brush in the middle of the stretched corner cell must edit its hit
    // triangle even when unrelated perimeter samples fall inside the brush.
    Terrain stretched;
    stretched.data = Terrains::makeData();
    Terrains::moveCorner(stretched, 0, -8.f, -6.f);
    const auto stretchedCorner = Terrains::point(*stretched.data, 0, 0);
    const auto firstInterior = Terrains::point(*stretched.data, 1, 1);
    const Vec3 stretchedCenter{(stretchedCorner.x + firstInterior.x) * .5f,
                               0.f,
                               (stretchedCorner.z + firstInterior.z) * .5f};
    Vec3 stretchedHit{};
    assert(Terrains::intersect(*stretched.data,
                               {stretchedCenter.x, 100.f, stretchedCenter.z},
                               {0.f, -1.f, 0.f},
                               stretchedHit));
    const float heightBeforeBrush =
        Terrains::height(*stretched.data, stretchedHit.x, stretchedHit.z);
    for (const auto vertex : {Terrains::point(*stretched.data, 1, 0),
                              Terrains::point(*stretched.data, 0, 1),
                              Terrains::point(*stretched.data, 1, 1)}) {
        const float dx = vertex.x - stretchedHit.x, dz = vertex.z - stretchedHit.z;
        assert(dx * dx + dz * dz > 16.f);
    }
    const auto unrelatedPerimeterSample = Terrains::point(*stretched.data, 3, 0);
    const float unrelatedX = unrelatedPerimeterSample.x - stretchedHit.x;
    const float unrelatedZ = unrelatedPerimeterSample.z - stretchedHit.z;
    assert(unrelatedX * unrelatedX + unrelatedZ * unrelatedZ < 16.f);
    constexpr float expectedRaise = 1.f; // strength 2 * dt .5 at the brush center.
    Terrains::brush(stretched, stretchedHit, 0, 4.f, 2.f, .5f, 0.f, 0, .5f);
    assert(std::any_of(stretched.data->heights.begin(),
                       stretched.data->heights.end(),
                       [](float value) { return value > 0.f; }));
    assert(std::abs(Terrains::height(*stretched.data, stretchedHit.x, stretchedHit.z) -
                    heightBeforeBrush - expectedRaise) < 1e-4f);
    Terrains::brush(stretched, stretchedHit, 4, 4.f, 1.f, .5f, 0.f, 1, .5f);
    // The picked cell is the second triangle in the top-left corner quad; its
    // nearest contributing vertex is (x=1, z=0), index 1. It lies outside the
    // brush disk, so the paint must reach it through the same surface fallback.
    assert(stretched.data->weights[1][1] > 0.f);

    // Resizing preserves the height samples but can make their world spacing
    // wider than a small brush. The surface point under the cursor must still
    // receive the full gradual Raise delta, not a fraction from one vertex.
    Terrain resized;
    resized.data = Terrains::makeData();
    resized.data->heights.assign(resized.data->heights.size(), 5.f);
    Terrains::invalidate(*resized.data);
    Terrains::resize(resized, 256.f);
    const float resizedCell = resized.data->size / (resized.data->resolution - 1);
    const Vec3 resizedHit{64.5f * resizedCell, 0.f, 64.5f * resizedCell};
    const float resizedHeightBefore = Terrains::height(*resized.data, resizedHit.x, resizedHit.z);
    Terrains::brush(resized, resizedHit, 0, .25f, 2.f, .5f, 0.f, 0, .5f);
    assert(std::abs(Terrains::height(*resized.data, resizedHit.x, resizedHit.z) -
                    resizedHeightBefore - expectedRaise) < 1e-4f);
    Terrains::brush(resized, resizedHit, 1, .25f, 2.f, .5f, 0.f, 0, .5f);
    assert(std::abs(Terrains::height(*resized.data, resizedHit.x, resizedHit.z) -
                    resizedHeightBefore) < 1e-4f);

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
    // Terrain editor settings are project format 36; Canvas, Decal, and Recoil
    // components use later format increments.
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

    // Exercise the real prefab expansion path with a representative forest and
    // record its cold-load cost before making any speculative optimization.
    const auto profileRoot =
        std::filesystem::temp_directory_path() /
        ("LegacyEngineTreeProfile-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    AssetManager profileAssets;
    profileAssets.root = profileRoot / "Assets";
    std::filesystem::create_directories(profileAssets.root / "Trees");
    World treePrefab;
    const Entity treeRoot = treePrefab.create();
    treePrefab.add(treeRoot, Transform{});
    treePrefab.add(treeRoot, ObjectName{"Oak"});
    for (int i = 0; i < 4; ++i) {
        const Entity child = treePrefab.create();
        treePrefab.add(child, Transform{});
        treePrefab.add(child, ObjectName{"Branch"});
        treePrefab.add(child, Parent{treeRoot, Transform{}});
    }
    Prefabs::save(profileAssets, "Trees/Oak.prefab", treePrefab, treeRoot, meshes);

    World forest;
    const Entity terrainEntity = forest.create();
    forest.add(terrainEntity, Transform{});
    Terrain forestTerrain;
    forestTerrain.data = Terrains::makeData();
    forestTerrain.data->treeTypes.push_back(Terrains::FoliagePrototype{});
    forestTerrain.data->treeTypes.back().asset = "Trees/Oak.prefab";
    constexpr std::size_t profiledTrees = 1024;
    for (std::size_t i = 0; i < profiledTrees; ++i) {
        forestTerrain.data->trees.push_back(
            {float(i % 64), float(i / 64), 1.f, 0.f, 0});
    }
    forest.add(terrainEntity, std::move(forestTerrain));

    Terrains::TreePrefabs treeLoader;
    double totalLoadMs = 0, peakFrameMs = 0;
    std::size_t updateCount = 0;
    do {
        const auto start = std::chrono::steady_clock::now();
        treeLoader.update(forest, profileAssets, meshes);
        const double elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                .count();
        totalLoadMs += elapsed;
        peakFrameMs = std::max(peakFrameMs, elapsed);
        ++updateCount;
        assert(updateCount <= 256);
    } while (treeLoader.streaming());
    std::size_t loadedTrees = 0;
    forest.eachReadOnly<TerrainTreeMember>([&](Entity entity, const TerrainTreeMember& member) {
        loadedTrees += entity == member.anchor && !member.key.empty();
    });
    assert(loadedTrees == profiledTrees);
    std::cout << "Tree prefab profile: " << profiledTrees << " placements, " << updateCount
              << " updates, " << totalLoadMs << " ms total, " << peakFrameMs
              << " ms peak update\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(1050));
    const auto refreshStart = std::chrono::steady_clock::now();
    treeLoader.update(forest, profileAssets, meshes);
    const double refreshMs = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - refreshStart)
                                 .count();
    assert(!treeLoader.streaming());
    std::cout << "Tree prefab unchanged-source refresh: " << refreshMs << " ms\n";

    World constrainedForest;
    const Entity constrainedTerrain = constrainedForest.create();
    constrainedForest.add(constrainedTerrain, Transform{});
    Terrain constrainedData;
    constrainedData.data = Terrains::makeData();
    constrainedData.data->treeTypes.push_back(Terrains::FoliagePrototype{});
    constrainedData.data->treeTypes.back().asset = "Trees/Oak.prefab";
    constrainedData.data->trees.push_back({1.f, 1.f, 1.f, 0.f, 0});
    constrainedForest.add(constrainedTerrain, std::move(constrainedData));
    constrainedForest.sealEntityStorage(constrainedForest.entities().size() + 1);
    Terrains::TreePrefabs constrainedLoader;
    const auto applicationLogPriority = SDL_GetLogPriority(SDL_LOG_CATEGORY_APPLICATION);
    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_CRITICAL);
    constrainedLoader.update(constrainedForest, profileAssets, meshes);
    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, applicationLogPriority);
    assert(constrainedForest.entities().size() == 1);
    std::size_t rolledBackMembers = 0;
    constrainedForest.eachReadOnly<TerrainTreeMember>(
        [&](Entity, const TerrainTreeMember&) { ++rolledBackMembers; });
    assert(rolledBackMembers == 0);
    constrainedForest.unsealStorage();

    std::error_code cleanupError;
    std::filesystem::remove_all(profileRoot, cleanupError);
}
