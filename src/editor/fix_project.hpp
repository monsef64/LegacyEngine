#pragma once
#include "assets/assets.hpp"
#include "project/project_io.hpp"
#include <map>
#include <vector>

// Validate first, back up every changed source, then write replacements. Originals
// are removed only after every replacement and scene/prefab write has succeeded.
inline void fixProjectAssets(AssetManager& assets, const ProjectIO::Meshes& meshes) {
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
        ProjectIO::decode((prefab ? original.at("scene") : original).dump(), loaded, meshes);
        auto cleaned = parseJson(ProjectIO::encode(
            loaded.world, loaded.source, loaded.camera, meshes, loaded.assetDirectory));
        if (prefab) {
            cleaned = Json{{"format", "LegacyEnginePrefab"}, {"version", 1}, {"scene", cleaned}};
        }
        changes.emplace_back(assets.resolve(file), std::move(cleaned));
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
}
