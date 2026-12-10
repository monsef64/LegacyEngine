#pragma once
#include "assets/assets.hpp"
#include "project/project_io.hpp"
#include <map>
#include <vector>

// Validate every replacement first, back up changed sources, then write them.
// Recovery is opt-in: launch-time repair may normalize invalid authored properties,
// while the legacy in-project command retains its strict validation behavior.
inline std::size_t fixProjectAssets(AssetManager& assets,
                                    const ProjectIO::Meshes& meshes,
                                    bool recoverInvalidProperties = false) {
    const auto files = assets.files();
    std::vector<std::pair<std::filesystem::path, Json>> changes;
    for (const auto& file : files) {
        const auto extension = AssetManager::extension(file);

        if (extension != ".level" && extension != ".prefab") {
            continue;
        }
        const auto original = readJsonFile(assets.resolve(file), ProjectIO::maxBytes);
        const bool prefab = extension == ".prefab";
        if (prefab &&
            (original.at("format") != "LegacyEnginePrefab" || original.at("version") != 1)) {
            throw std::runtime_error("Unsupported prefab: " + file);
        }
        ProjectIO::Loaded loaded;
        const auto scene = (prefab ? original.at("scene") : original).dump();
        if (recoverInvalidProperties) {
            ProjectIO::decodeForLoad(scene, loaded, meshes);
        } else {
            ProjectIO::decode(scene, loaded, meshes);
        }
        auto cleaned = parseJson(ProjectIO::encode(
            loaded.world, loaded.source, loaded.camera, meshes, loaded.assetDirectory));
        if (prefab) {
            cleaned = Json{{"format", "LegacyEnginePrefab"}, {"version", 1}, {"scene", cleaned}};
        }
        if (cleaned != original) {
            changes.emplace_back(assets.resolve(file), std::move(cleaned));
        }
    }
    auto backup = [](const std::filesystem::path& path) {
        if (!std::filesystem::exists(path.string() + ".before-fix.bak")) {
            std::filesystem::copy_file(path, path.string() + ".before-fix.bak");
        }
    };

    for (const auto& change : changes) {
        backup(change.first);
    }

    for (const auto& change : changes) {
        writeJsonFile(change.first, change.second);
    }
    return changes.size();
}

// Re-encode a project's own document using the same bounded recovery used by
// normal project loading. Unsupported formats and corrupt JSON are not guessed at.
// `assetDirectory` is returned so launch-time repair can locate custom asset roots.
inline bool fixProjectFile(const std::filesystem::path& project,
                           const ProjectIO::Meshes& meshes,
                           std::string& assetDirectory,
                           std::string& error) {
    Json document;
    try {
        document = readJsonFile(project, ProjectIO::maxBytes);
    } catch (const std::exception&) {
        // ProjectIO::load also accepts the older text format; keep trying that
        // path before rejecting the project.
    }
    const bool externalCamera =
        document.is_object() && document.contains("projectSettings") &&
        document["projectSettings"] == "Settings/ProjectSettings.json";
    World loadedWorld;
    std::string source;
    OrbitCamera camera;
    auto path = project.u8string();
    if (!ProjectIO::load(path,
                         loadedWorld,
                         source,
                         camera,
                         meshes,
                         error,
                         &assetDirectory)) {
        const auto originalError = error;
        // A damaged external editor-camera sidecar is optional state. If the
        // project content is otherwise recoverable, ignore it, retain any valid
        // inline camera (or use the default), and recreate the sidecar below.
        if (!document.is_object() || !document.contains("projectSettings")) {
            error = originalError;
            return false;
        }
        try {
            document.erase("projectSettings");
            if (!document.contains("editorCamera")) {
                World empty;
                document["editorCamera"] =
                    parseJson(ProjectIO::encode(empty, "", OrbitCamera{}, meshes))["editorCamera"];
            }
            ProjectIO::Loaded recovered;
            ProjectIO::decodeForLoad(document.dump(), recovered, meshes);
            loadedWorld.adopt(std::move(recovered.world));
            source = std::move(recovered.source);
            camera = recovered.camera;
            assetDirectory = std::move(recovered.assetDirectory);
        } catch (const std::exception&) {
            error = originalError;
            return false;
        }
    }

    try {
        const auto directory = assetDirectory.empty() ? std::string("Assets") : assetDirectory;
        const auto encoded = ProjectIO::encode(loadedWorld, source, camera, meshes, directory);
        ProjectIO::Loaded checked;
        ProjectIO::decode(encoded, checked, meshes);
        auto repaired = parseJson(encoded);
        if (externalCamera) {
            writeJsonFile(project.parent_path() / "Settings" / "ProjectSettings.json",
                          Json{{"version", 1}, {"editorCamera", repaired.at("editorCamera")}});
            repaired.erase("editorCamera");
            repaired["projectSettings"] = "Settings/ProjectSettings.json";
        }
        writeJsonFile(project, repaired);
        assetDirectory = directory;
        error.clear();
        return true;
    } catch (const std::exception& failure) {
        error = failure.what();
        return false;
    }
}
