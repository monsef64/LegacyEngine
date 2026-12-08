#pragma once
#include "core/math.hpp"
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
struct MaterialProperties {
    int shader = 0; // 0 Diffuse, 1 Diffuse Bumped, 2 Diffuse Transparent (texture alpha), 3 Diffuse
                    // Reflection, 4 Stochastic Texture Sampling, 5 Trees (two-sided alpha cutout)
    Vec3 color{1, 1, 1};
    std::string texture, normalMap;
    float alpha = 1; // Opacity multiplier for Diffuse Transparent; old materials default opaque.
    float normalStrength = 1, tilingX = 1, tilingY = 1, specular = 0;
};
enum MaterialOverride : unsigned {
    MaterialColor = 1,
    MaterialTexture = 2,
    MaterialNormal = 4,
    MaterialShader = 8,
    MaterialStrength = 16,
    MaterialTiling = 32,
    MaterialSpecular = 64,
    MaterialAlpha = 128
};
// Runtime validation must not create temporary filesystem paths/strings.
// Exported asset names use a portable relative namespace on both platforms.
inline bool materialPathValid(const std::string& path) {
    if (path.size() > 4096 || path.find('\0') != std::string::npos ||
        path.find(':') != std::string::npos ||
        (!path.empty() && (path.front() == '/' || path.front() == '\\'))) {
        return false;
    }
    const std::string_view view(path);
    std::size_t begin = 0;
    while (begin < view.size()) {
        const auto end = view.find_first_of("/\\", begin);
        const auto segment = view.substr(begin, end == view.npos ? view.npos : end - begin);
        if (segment == "..") {
            return false;
        }
        if (end == view.npos) {
            break;
        }
        begin = end + 1;
    }
    return true;
}
inline bool
materialExtensionEquals(const std::string& path, std::string_view expected, bool foldCase = true) {
    const std::string_view view(path);
    const auto slash = view.find_last_of("/\\");
    const auto leaf = slash == view.npos ? 0 : slash + 1;
    const auto dot = view.find_last_of('.');
    if (dot == view.npos || dot <= leaf || view.size() - dot != expected.size()) {
        return false;
    }
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto c = static_cast<unsigned char>(view[dot + i]);
        if ((foldCase ? std::tolower(c) : c) != expected[i]) {
            return false;
        }
    }
    return true;
}
inline bool materialTexturePath(const std::string& path) {
    return materialPathValid(path) &&
           (path.empty() || materialExtensionEquals(path, ".png") ||
            materialExtensionEquals(path, ".jpg") || materialExtensionEquals(path, ".jpeg") ||
            materialExtensionEquals(path, ".bmp") || materialExtensionEquals(path, ".tga") ||
            materialExtensionEquals(path, ".letex"));
}
inline bool validMaterial(const MaterialProperties& p) {
    auto color = [](float x) { return std::isfinite(x) && x >= 0 && x <= 100; };
    return std::isfinite(p.alpha) && p.alpha >= 0 && p.alpha <= 1 &&
           (p.shader >= 0 && p.shader <= 5) && color(p.color.x) && color(p.color.y) &&
           color(p.color.z) && materialTexturePath(p.texture) && materialTexturePath(p.normalMap) &&
           std::isfinite(p.normalStrength) && p.normalStrength >= 0 && p.normalStrength <= 4 &&
           std::isfinite(p.tilingX) && std::isfinite(p.tilingY) && std::abs(p.tilingX) >= .001f &&
           std::abs(p.tilingY) >= .001f && std::abs(p.tilingX) <= 1000 &&
           std::abs(p.tilingY) <= 1000 && std::isfinite(p.specular) && p.specular >= 0 &&
           p.specular <= 1;
}
inline MaterialProperties
applyMaterialOverrides(MaterialProperties p, const MaterialProperties& v, unsigned mask) {
    if (mask & MaterialAlpha) {
        p.alpha = v.alpha;
    }
    if (mask & MaterialColor) {
        p.color = v.color;
    }
    if (mask & MaterialTexture) {
        p.texture = v.texture;
    }
    if (mask & MaterialNormal) {
        p.normalMap = v.normalMap;
    }
    if (mask & MaterialShader) {
        p.shader = v.shader;
    }
    if (mask & MaterialStrength) {
        p.normalStrength = v.normalStrength;
    }
    if (mask & MaterialTiling) {
        p.tilingX = v.tilingX;
        p.tilingY = v.tilingY;
    }
    if (mask & MaterialSpecular) {
        p.specular = v.specular;
    }
    return p;
}
