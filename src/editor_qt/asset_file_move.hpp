#pragma once
#include "assets/assets.hpp"
#include "editor_qt/asset_creation.hpp"
#include <QFile>

namespace QtAssetFileMove {
inline void renameNoReplace(const std::filesystem::path& source,
                            const std::filesystem::path& destination) {
    QFile file(QString::fromStdString(source.u8string()));
    if (!file.rename(QString::fromStdString(destination.u8string()))) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}
inline void
move(const AssetManager& assets, const std::string& source, const std::string& destination) {
    if (source.empty() || destination.empty() || embeddedAsset(source) ||
        embeddedAsset(destination)) {
        throw std::runtime_error("Choose standalone project asset paths");
    }
    if (source == destination) {
        return;
    }
    QtAssetCreation::validateLeaf(std::filesystem::path(destination).filename());
    const auto extension = AssetManager::extension(source);
    if (extension == ".level" || extension == ".legacy" ||
        (source.size() >= 12 && source.compare(source.size() - 12, 12, ".import.json") == 0)) {
        throw std::runtime_error(
            "Scene/project files and independent import sidecars are not supported by this action");
    }
    if (extension != AssetManager::extension(destination)) {
        throw std::runtime_error("Keep the existing file extension");
    }
    if (std::filesystem::is_symlink(assets.root / source) ||
        std::filesystem::is_symlink(assets.root / destination)) {
        throw std::runtime_error("File symlinks cannot be renamed/moved here");
    }
    const auto from = assets.resolve(source), to = assets.resolve(destination);
    if (!std::filesystem::is_regular_file(from) ||
        !std::filesystem::is_directory(to.parent_path())) {
        throw std::runtime_error("Choose a regular source and an existing destination folder");
    }
    if (std::filesystem::exists(to)) {
        throw std::runtime_error("Destination exists; nothing was replaced");
    }
    if (from.parent_path() != to.parent_path() &&
        (sourceModelAsset(source) || extension == ".luau" || extension == ".lua" ||
         extension == ".ls")) {
        throw std::runtime_error(
            "Source model/script folder moves require dependency relocation and are not enabled yet");
    }
    const auto sidecarName = source + ".import.json";
    const auto targetSidecarName = destination + ".import.json";
    if (std::filesystem::is_symlink(assets.root / sidecarName) ||
        std::filesystem::is_symlink(assets.root / targetSidecarName)) {
        throw std::runtime_error("Import sidecar paths may not be symlinks");
    }
    const auto sidecar = assets.resolve(sidecarName),
               targetSidecar = assets.resolve(targetSidecarName);
    const bool hasSidecar = std::filesystem::exists(sidecar);
    if (hasSidecar && !std::filesystem::is_regular_file(sidecar)) {
        throw std::runtime_error("Invalid import sidecar");
    }
    if (std::filesystem::exists(targetSidecar)) {
        throw std::runtime_error("Destination import sidecar already exists");
    }
    renameNoReplace(from, to);
    try {
        if (hasSidecar) {
            renameNoReplace(sidecar, targetSidecar);
        }
    } catch (const std::exception& error) {
        const std::string failure = error.what();
        try {
            renameNoReplace(to, from);
        } catch (const std::exception& rollback) {
            ++modelAssetRevision;
            throw std::runtime_error("Sidecar move failed: " + failure + ". ROLLBACK FAILED: " +
                                     rollback.what() + ". Main file remains at " + to.u8string() +
                                     "; sidecar remains at " + sidecar.u8string());
        }
        throw std::runtime_error("Sidecar move failed; main file restored: " + failure);
    }
    ++modelAssetRevision;
}
// Folder rename/move only: no sidecar or per-file work is needed because the
// whole tree moves as one directory. Cross-filesystem moves are rejected rather
// than copying a partially verified tree.
inline void moveDirectory(const AssetManager& assets,
                          const std::string& source,
                          const std::string& destination) {
    if (source.empty() || destination.empty() || source == "." || source == destination ||
        std::filesystem::path(source).is_absolute() ||
        std::filesystem::path(destination).is_absolute() || embeddedAsset(source) ||
        embeddedAsset(destination)) {
        throw std::runtime_error("Choose project-relative folder paths");
    }
    QtAssetCreation::validateLeaf(std::filesystem::path(destination).filename());
    const auto from = assets.resolve(source), to = assets.resolve(destination);
    if (!std::filesystem::is_directory(from) || std::filesystem::is_symlink(from)) {
        throw std::runtime_error("Choose an existing non-symlink folder");
    }
    if (std::filesystem::exists(to) || std::filesystem::is_symlink(to)) {
        throw std::runtime_error("Destination exists; nothing was replaced");
    }
    if (!std::filesystem::is_directory(to.parent_path()) ||
        std::filesystem::is_symlink(to.parent_path())) {
        throw std::runtime_error("Choose an existing destination folder");
    }
    const auto inside = to.lexically_relative(from);
    if (inside.empty() || *inside.begin() != "..") {
        throw std::runtime_error("Cannot move a folder into itself");
    }
    std::error_code error;
    std::filesystem::rename(from, to, error);
    if (error) {
        throw std::runtime_error("Cannot move folder: " + error.message());
    }
    ++modelAssetRevision;
}
} // namespace QtAssetFileMove
