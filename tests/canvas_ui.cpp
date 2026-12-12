#include "editor/editor_history.hpp"
#include "editor/fix_project.hpp"
#include "project/export_dependencies.hpp"
#include "project/project_io.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>

int main() {
    const ProjectIO::Meshes meshes{MeshHandle{1},
                                  MeshHandle{2},
                                  MeshHandle{3},
                                  MeshHandle{4},
                                  MeshHandle{5},
                                  MeshHandle{6}};
    World canvasWorld;
    const Entity canvasEntity = canvasWorld.create();
    canvasWorld.add(canvasEntity, ObjectName{"Asset HUD"});
    canvasWorld.add(canvasEntity, Canvas{true, "UI/HUD.rml", "UI/HUD.rcss"});

    const auto encoded = ProjectIO::encode(canvasWorld, "", OrbitCamera{}, meshes);
    const auto canvasJson = parseJson(encoded);
    assert(canvasJson.at("version") == 38);
    assert(canvasJson.at("objects")[0].at("components").at("Canvas").at("rml") ==
           "UI/HUD.rml");

    ProjectIO::Loaded loaded;
    ProjectIO::decode(encoded, loaded, meshes);
    const auto* roundTrip = loaded.world.tryGet<Canvas>(canvasEntity);
    assert(roundTrip && roundTrip->enabled && roundTrip->rml == "UI/HUD.rml" &&
           roundTrip->rcss == "UI/HUD.rcss");
    ProjectIO::Loaded legacyLoaded;
    ProjectIO::decodeLegacy(ProjectIO::encodeLegacy(canvasWorld, "", OrbitCamera{}, meshes),
                             legacyLoaded,
                             meshes);
    const auto* legacyCanvas = legacyLoaded.world.tryGet<Canvas>(canvasEntity);
    assert(legacyCanvas && legacyCanvas->rml == "UI/HUD.rml" &&
           legacyCanvas->rcss == "UI/HUD.rcss");

    assert(uiAssetPathValid("UI/image.png"));
    assert(!uiAssetPathValid("../outside.png"));
    assert(!uiAssetPathValid("UI\\absolute.png"));
    assert(canvasAssetPathValid("UI/HUD.rml", ".rml"));
    assert(canvasAssetPathValid("UI/HUD.RCSS", ".rcss"));
    assert(!canvasAssetPathValid("../HUD.rml", ".rml"));
    assert(!canvasAssetPathValid("UI/HUD.rcss", ".rml"));

    // Version 39 is reserved for Recoil's existing wire slot and remains
    // readable after the legacy UI Designer component is removed.
    World recoilWorld;
    const Entity recoilEntity = recoilWorld.create();
    recoilWorld.add(recoilEntity, Recoil{});
    const auto recoilJson = parseJson(ProjectIO::encode(recoilWorld, "", OrbitCamera{}, meshes));
    assert(recoilJson.at("version") == 39);
    ProjectIO::Loaded recoilLoaded;
    ProjectIO::decode(recoilJson.dump(), recoilLoaded, meshes);
    assert(recoilLoaded.world.has<Recoil>(recoilEntity));

    bool rejected = false;
    auto malformedCanvas = canvasJson;
    malformedCanvas["objects"][0]["components"]["Canvas"]["rml"] = "../outside.rml";
    try {
        ProjectIO::Loaded invalid;
        ProjectIO::decode(malformedCanvas.dump(), invalid, meshes);
    } catch (const std::exception&) {
        rejected = true;
    }
    assert(rejected);

    EditorHistory history(canvasWorld);
    auto& editableCanvas = canvasWorld.get<Canvas>(canvasEntity);
    editableCanvas.rcss = "UI/Theme.rcss";
    history.observe(canvasWorld, canvasEntity, false);
    Entity selection{};
    assert(history.canUndo() && history.undo(canvasWorld, selection));
    assert(canvasWorld.get<Canvas>(canvasEntity).rcss == "UI/HUD.rcss");
    assert(history.canRedo() && history.redo(canvasWorld, selection));
    assert(canvasWorld.get<Canvas>(canvasEntity).rcss == "UI/Theme.rcss");
    canvasWorld.get<Canvas>(canvasEntity).enabled = false;
    history.observe(canvasWorld, canvasEntity, false);
    assert(history.canUndo() && history.undo(canvasWorld, selection));
    assert(canvasWorld.get<Canvas>(canvasEntity).enabled);
    assert(history.canRedo() && history.redo(canvasWorld, selection));
    assert(!canvasWorld.get<Canvas>(canvasEntity).enabled);

    // Projects saved by older editor versions contain a custom GameplayUI field.
    // It is intentionally ignored on load and discarded by Fix Project's rewrite.
    auto oldScene = canvasJson;
    oldScene["objects"][0]["components"]["GameplayUI"] =
        Json{{"width", 1280}, {"height", 720}, {"elements", Json::array()}};
    ProjectIO::Loaded oldLoaded;
    ProjectIO::decode(oldScene.dump(), oldLoaded, meshes);
    const auto currentProjectSave =
        parseJson(ProjectIO::encode(oldLoaded.world, "", oldLoaded.camera, meshes));
    assert(!currentProjectSave.at("objects")[0].at("components").contains("GameplayUI"));
    assert(currentProjectSave.at("objects")[0].at("components").contains("Canvas"));

    const auto temporaryRoot = std::filesystem::temp_directory_path() /
                               ("LegacyEngineCanvasFix-" + std::to_string(
                                    std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto assetRoot = temporaryRoot / "Assets";
    std::filesystem::create_directories(assetRoot);
    AssetManager assets;
    assets.root = assetRoot;
    const auto levelPath = assets.resolve("Levels/Main.level");
    const auto prefabPath = assets.resolve("Prefabs/Legacy.prefab");
    writeJsonFile(levelPath, oldScene);
    writeJsonFile(prefabPath,
                  Json{{"format", "LegacyEnginePrefab"},
                       {"version", 1},
                       {"scene", oldScene}});

    assert(fixProjectAssets(assets, meshes) == 2);
    const auto fixedLevel = readJsonFile(levelPath, ProjectIO::maxBytes);
    const auto fixedPrefab = readJsonFile(prefabPath, ProjectIO::maxBytes);
    assert(!fixedLevel.at("objects")[0].at("components").contains("GameplayUI"));
    assert(fixedLevel.at("objects")[0].at("components").contains("Canvas"));
    assert(!fixedPrefab.at("scene").at("objects")[0].at("components").contains("GameplayUI"));
    assert(fixedPrefab.at("scene").at("objects")[0].at("components").contains("Canvas"));
    assert(!std::filesystem::exists(levelPath.string() + ".before-fix.bak"));
    assert(!std::filesystem::exists(prefabPath.string() + ".before-fix.bak"));

    const auto projectPath = temporaryRoot / "Current.project";
    writeJsonFile(projectPath, oldScene);
    std::string projectAssetDirectory, fixError;
    assert(fixProjectFile(projectPath, meshes, projectAssetDirectory, fixError));
    assert(fixError.empty());
    const auto fixedProject = readJsonFile(projectPath, ProjectIO::maxBytes);
    assert(!fixedProject.at("objects")[0].at("components").contains("GameplayUI"));
    assert(fixedProject.at("objects")[0].at("components").contains("Canvas"));
    assert(!std::filesystem::exists(projectPath.string() + ".before-fix.bak"));

    const auto exportAssetsRoot = temporaryRoot / "ExportAssets";
    std::filesystem::create_directories(exportAssetsRoot);
    AssetManager exportAssets;
    exportAssets.root = exportAssetsRoot;
    auto writeAsset = [&](const std::string& path, const std::string& contents) {
        const auto file = exportAssets.resolve(path);
        std::filesystem::create_directories(file.parent_path());
        std::ofstream output(file, std::ios::binary);
        output << contents;
        assert(bool(output));
    };
    writeAsset("UI/HUD.rml",
               R"rml(<rml><head><link type="text/rcss" href="../Styles/embedded.rcss" />
</head><body><img src="/Images/logo.png" /></body></rml>)rml");
    writeAsset("UI/HUD.rcss",
               R"rcss(@import "palette.rcss"; .hud { background-image: url("../Images/background.png"); })rcss");
    writeAsset("UI/palette.rcss", R"rcss(@import "Shared/typography.rcss";)rcss");
    writeAsset("palette.rcss", "/* root-level decoy */");
    writeAsset("embedded.rcss", "/* root-level decoy */");
    writeAsset("Styles/embedded.rcss",
               R"rcss(@import "/UI/Shared/typography.rcss"; .icon { background-image: url("../Images/icon.png"); }
.legacy { background-image: url("..\Images\backslash.png"); })rcss");
    writeAsset("UI/Shared/typography.rcss", "body { font-family: Roboto; }");
    writeAsset("Images/logo.png", "logo");
    writeAsset("Images/background.png", "background");
    writeAsset("Images/icon.png", "icon");
    writeAsset("Images/backslash.png", "backslash");
    writeAsset("Images/unreferenced.png", "not referenced");
    const auto dependencies =
        GameExport::exportDependencies(exportAssets, encoded, "", false);
    for (const auto* expected : {"UI/HUD.rml",
                                 "UI/HUD.rcss",
                                 "UI/palette.rcss",
                                 "UI/Shared/typography.rcss",
                                 "Styles/embedded.rcss",
                                 "Images/logo.png",
                                 "Images/background.png",
                                 "Images/icon.png",
                                 "Images/backslash.png"}) {
        assert(dependencies.count(expected));
    }
    assert(!dependencies.count("Images/unreferenced.png"));
    assert(!dependencies.count("palette.rcss"));
    assert(!dependencies.count("embedded.rcss"));
    std::filesystem::remove_all(temporaryRoot);
}
