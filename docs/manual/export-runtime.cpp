// Native export builder -> lazy mounted VFS fixture. Run the resulting player
// with --validate-package for the separate-process, display-free integrity check.
#include "levels/level_system.hpp"
#include "models/model_asset.hpp"
#include "prefabs/prefab.hpp"
#include "project/export_dependencies.hpp"
#include "project/game_export.hpp"
#include "project/project_io.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: export-runtime PLAYER_TEMPLATE ENGINE_DATA\n";
        return 2;
    }
    const auto fixture = std::filesystem::absolute(".cache/export-runtime-manual");
    std::filesystem::remove_all(fixture);
    AssetManager assets;
    assets.root = fixture / "Project" / "Assets";
    std::filesystem::create_directories(assets.root / "Scripts");
    std::filesystem::create_directories(assets.root / "Data");
    std::filesystem::create_directories(assets.root / "Models");
    std::filesystem::create_directories(fixture / "Project" / "Settings");
    // A version-2 model can own the import scale while its mesh is a separate
    // version-1 asset. The root scale must survive the same export/VFS path used
    // by the standalone player; otherwise the exported model silently stays at 1x.
    writeJsonFile(assets.resolve("Models/Scale.mesh"),
                  Json{{"format", "LegacyEngineMesh"},
                       {"version", 1},
                       {"vertices",
                        Json::array({Json::array({0, 0, 0, 0, 0, 1, 0, 0}),
                                     Json::array({1, 0, 0, 0, 0, 1, 1, 0}),
                                     Json::array({0, 1, 0, 0, 0, 1, 0, 1})})}});
    writeJsonFile(
        assets.resolve("Models/Scale.model"),
        Json{{"format", "LegacyEngineMesh"},
             {"version", 2},
             {"importScale", 3.f},
             {"parts",
              Json::array(
                  {Json{{"name", "Scaled"}, {"mesh", "Models/Scale.mesh"}, {"material", ""}}})}});
    {
        std::ofstream out(assets.root / "Models/SourceScale.obj");
        out << "o SourceScale\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    }
    saveModelImportScale(assets, "Models/SourceScale.obj", 2.f);
    {
        std::ofstream out(assets.root / "Scripts/ping.luau");
        out << "print('export probe')\n"
               "spawn('Prefabs/Crate.prefab', {0, 0, 0}, {0, 0, 0})\n";
    }
    // Build a real serialized prefab that references a model container, which in
    // turn references a mesh. Prefabs are LEMZ-compressed assets; export must
    // decode them to discover and package the complete dependency closure.
    const ProjectIO::Meshes prefabMeshes{MeshHandle{1},
                                         MeshHandle{2},
                                         MeshHandle{3},
                                         MeshHandle{4},
                                         MeshHandle{5},
                                         MeshHandle{6}};
    World prefabWorld;
    const auto prefabRoot = prefabWorld.create();
    prefabWorld.add(prefabRoot, Transform{});
    MeshRenderer prefabRenderer;
    prefabRenderer.model = "Models/Crate.model";
    prefabWorld.add(prefabRoot, prefabRenderer);
    const auto prefabScene =
        parseJson(ProjectIO::encode(prefabWorld, "", OrbitCamera{}, prefabMeshes));
    writeJsonFile(assets.resolve("Prefabs/Crate.prefab"),
                  Json{{"format", "LegacyEnginePrefab"},
                       {"version", 1},
                       {"scene", prefabScene}});
    writeJsonFile(assets.resolve("Models/Crate.model"),
                  Json{{"format", "LegacyEngineMesh"},
                       {"version", 2},
                       {"parts", Json::array({Json{{"mesh", "Meshes/Crate.mesh"}}})}});
    writeJsonFile(assets.resolve("Meshes/Crate.mesh"),
                  Json{{"format", "LegacyEngineMesh"},
                       {"version", 1},
                       {"vertices",
                        Json::array({Json::array({0, 0, 0, 0, 0, 1, 0, 0}),
                                     Json::array({1, 0, 0, 0, 0, 1, 1, 0}),
                                     Json::array({0, 1, 0, 0, 0, 1, 0, 1})})}});
    {
        std::ofstream out(assets.root / "Data/large.bin", std::ios::binary);
        for (unsigned i = 0; i < 1024 * 1024 + 79; ++i) {
            out.put(char(i % 251));
        }
    }
    {
        std::ofstream out(assets.root / "unused.bin");
        out << "must not export";
    }
    // Exercise the same dependency preparation used by level transitions. The
    // level contains only a prefab link; the prefab/model/mesh chain must be in
    // the prepared upload set before a level can be published.
    World levelWorld;
    const auto levelRoot = levelWorld.create();
    levelWorld.add(levelRoot, Transform{});
    levelWorld.add(levelRoot, PrefabInstance{"Prefabs/Crate.prefab"});
    const auto levelScene =
        ProjectIO::encode(levelWorld, "", OrbitCamera{}, prefabMeshes);
    const auto prepared = LevelSystem::prepare(assets, prefabMeshes, "Main", levelScene);
    for (const auto* expected : {"Prefabs/Crate.prefab",
                                 "Models/Crate.model",
                                 "Meshes/Crate.mesh"}) {
        assert(prepared.assets.count(expected));
    }
    writeJsonFile(fixture / "Project/Settings/ExportAssets.json",
                  Json{{"include", Json::array({"Data/large.bin"})}});
    World world;
    const auto entity = world.create();
    world.add(entity, Transform{});
    LuauScript script;
    script.path = "Scripts/ping.luau";
    world.add(entity, std::move(script));
    const auto scaledEntity = world.create();
    Transform scaledTransform;
    scaledTransform.scale = {2, 3, 4};
    world.add(scaledEntity, scaledTransform);
    MeshRenderer scaledRenderer{prefabMeshes[2]};
    scaledRenderer.model = "Models/Scale.model";
    world.add(scaledEntity, scaledRenderer);
    const auto sourceEntity = world.create();
    world.add(sourceEntity, Transform{});
    MeshRenderer sourceRenderer{prefabMeshes[2]};
    sourceRenderer.model = "Models/SourceScale.obj#Mesh_0.mesh";
    world.add(sourceEntity, sourceRenderer);
    const auto scene = ProjectIO::encode(world, "", OrbitCamera{}, prefabMeshes);
    const auto dependencies = GameExport::exportDependencies(assets, scene, "", false);
    for (const auto* expected : {"Scripts/ping.luau",
                                 "Prefabs/Crate.prefab",
                                 "Models/Crate.model",
                                 "Meshes/Crate.mesh",
                                 "Models/Scale.model",
                                 "Models/Scale.mesh",
                                 "Models/SourceScale.obj",
                                 "Models/SourceScale.obj.import.json"}) {
        if (!dependencies.count(expected)) {
            std::cerr << "dependency closure omitted " << expected << '\n';
        }
        assert(dependencies.count(expected));
    }
    assert(!dependencies.count("unused.bin"));
    GameExport::Settings settings;
    settings.name = "ExportProbe";
    settings.version = "1.0.0";
    settings.player = std::filesystem::absolute(argv[1]).string();
    settings.icon = (std::filesystem::absolute(argv[2]) / "particles/fire.png").string();
    settings.output = (fixture / "Output").string();
    GameExport::build(settings, assets, scene, std::filesystem::absolute(argv[2]));
#ifdef _WIN32
    const auto executable = fixture / "Output/ExportProbe.exe";
#else
    const auto executable = fixture / "Output/ExportProbe";
#endif
    {
        GameExport::Mounted mounted;
        GameExport::mount(executable, mounted);
        AssetManager runtime;
        runtime.root = mounted.root / "Assets"; // exercise root-only registry bridge
        const auto names = runtime.files();
        assert(std::find(names.begin(), names.end(), "Scripts/ping.luau") != names.end());
        assert(std::find(names.begin(), names.end(), "Prefabs/Crate.prefab") != names.end());
        assert(std::find(names.begin(), names.end(), "Models/Crate.model") != names.end());
        assert(std::find(names.begin(), names.end(), "Meshes/Crate.mesh") != names.end());
        assert(std::find(names.begin(), names.end(), "Models/Scale.model") != names.end());
        assert(std::find(names.begin(), names.end(), "Models/Scale.mesh") != names.end());
        assert(std::find(names.begin(), names.end(), "Models/SourceScale.obj") != names.end());
        assert(std::find(names.begin(), names.end(), "Models/SourceScale.obj.import.json") !=
               names.end());
        assert(std::find(names.begin(), names.end(), "Data/large.bin") != names.end());
        assert(std::find(names.begin(), names.end(), "unused.bin") == names.end());
        assert(!std::filesystem::exists(runtime.root / "Data/large.bin"));
        auto prefab = Prefabs::load(runtime, "Prefabs/Crate.prefab", prefabMeshes);
        const auto prefabEntity = Prefabs::root(*prefab);
        assert(prefab->get<MeshRenderer>(prefabEntity).model == "Models/Crate.model");
        const auto crate = loadModelAsset(runtime, "Models/Crate.model");
        assert(crate.vertices.size() == 3);
        const auto scaled = loadModelAsset(runtime, "Models/Scale.model");
        assert(scaled.vertices.size() == 3);
        float maximumX = 0;
        for (const auto& vertex : scaled.vertices) {
            maximumX = std::max(maximumX, vertex.position.x);
        }
        assert(std::abs(maximumX - 3.f) < .001f);
        const auto sourceScale = loadModelAsset(runtime, "Models/SourceScale.obj#Mesh_0.mesh");
        assert(sourceScale.vertices.size() == 3);
        maximumX = 0;
        for (const auto& vertex : sourceScale.vertices) {
            maximumX = std::max(maximumX, vertex.position.x);
        }
        assert(std::abs(maximumX - 2.f) < .001f);
        const auto sourceBundle = loadModelAsset(runtime, "Models/SourceScale.obj");
        assert(sourceBundle.vertices.size() == 3);
        maximumX = 0;
        for (const auto& vertex : sourceBundle.vertices) {
            maximumX = std::max(maximumX, vertex.position.x);
        }
        assert(std::abs(maximumX - 2.f) < .001f);
        World exportedWorld;
        OrbitCamera exportedCamera;
        std::string exportedSource, exportedAssets;
        std::string loadError;
        assert(ProjectIO::load((mounted.root / "Game.legacy").string(),
                               exportedWorld,
                               exportedSource,
                               exportedCamera,
                               prefabMeshes,
                               loadError,
                               &exportedAssets));
        bool preservedTransformScale = false;
        Transform runtimeScale;
        exportedWorld.each<Transform, MeshRenderer>(
            [&](Entity, const Transform& transform, const MeshRenderer& renderer) {
                if (renderer.model == "Models/Scale.model") {
                    preservedTransformScale = transform.scale.x == 2.f &&
                                              transform.scale.y == 3.f && transform.scale.z == 4.f;
                    runtimeScale = transform;
                }
            });
        assert(preservedTransformScale);
        const auto modelMatrix =
            transformMatrix(runtimeScale.position, runtimeScale.rotation, runtimeScale.scale);
        float worldMaximumX = 0, worldMaximumY = 0;
        for (const auto& vertex : scaled.vertices) {
            const auto position = modelPoint(modelMatrix, vertex.position);
            worldMaximumX = std::max(worldMaximumX, position.x);
            worldMaximumY = std::max(worldMaximumY, position.y);
        }
        assert(std::abs(worldMaximumX - 6.f) < .001f);
        assert(std::abs(worldMaximumY - 9.f) < .001f);
        const auto path = runtime.resolve("Data/large.bin");
        assert(std::filesystem::file_size(path) == 1024 * 1024 + 79);
        std::ifstream in(path, std::ios::binary);
        for (unsigned i = 0; i < 1024 * 1024 + 79; ++i) {
            assert(in.get() == int(i % 251));
        }
    }
    std::cout << "EXPORT_RUNTIME_OK level/prefab/model dependency closure; root/source import scales; "
                 "Transform scale; prefab and mesh load; multi-chunk demand file; exact contents; "
                 "root-only VFS discovery\n";
    std::cout << "Validate separately: " << executable << " --validate-package\n";
}
