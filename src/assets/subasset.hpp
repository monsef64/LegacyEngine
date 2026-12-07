#pragma once
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
// Engine-owned losslessly compressed Radiance HDR panorama.
inline bool compressedHDRAsset(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    for (auto& c : extension) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return extension == ".lehdr";
}
inline bool compressedTextureAsset(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    for (auto& c : extension) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return extension == ".letex";
}
inline bool compressedImageAsset(const std::filesystem::path& path) {
    return compressedHDRAsset(path) || compressedTextureAsset(path);
}
// Original source models are decoded in memory; virtual members never require
// converted mesh files on disk. Legacy engine containers remain readable.
inline bool sourceModelAsset(const std::string& path) {
    auto ext = std::filesystem::path(path.substr(0, path.find('#'))).extension().string();
    for (auto& c : ext) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".m3d" || ext == ".vox";
}
// Reserved reference notation: relative/model.mesh#Mesh_0.mesh (or .leanim).
// Only the container is a filesystem object; members are JSON subdocuments.
inline bool embeddedAsset(const std::string& path) {
    const auto split = path.find('#');
    if (split == std::string::npos) {
        return false;
    }
    const auto extension = std::filesystem::path(path.substr(0, split)).extension();
    return sourceModelAsset(path.substr(0, split)) || extension == ".mesh" ||
           extension == ".model" || extension == ".lemesh";
}
inline std::filesystem::path assetContainerPath(const std::filesystem::path& path) {
    const auto value = path.generic_string();
    return embeddedAsset(value) ? std::filesystem::path(value.substr(0, value.find('#'))) : path;
}
inline std::string embeddedAssetName(const std::string& path) {
    const auto name = path.substr(path.find('#') + 1);
    if (name.empty() || name.size() > 256 || name == "." || name == ".." ||
        name.find_first_of("/\\#") != std::string::npos || name.find('\0') != std::string::npos) {
        throw std::runtime_error("Invalid embedded asset member");
    }
    return name;
}
