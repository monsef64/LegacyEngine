#pragma once
#include "materials/material.hpp"
#include "memory/resource_lease.hpp"
#include <array>
struct Skybox {
    int type = 0; // 0 six textures, 1 HDR equirectangular panorama
    Vec3 color{1, 1, 1};
    bool enabled = true;
    bool affectEnvironment = false;
    bool hdrCompression = true; // Packed RGB9_E5 GPU storage; original HDR asset stays unchanged.
    float environmentIntensity = 1;
    std::string right, left, top, bottom, front, back, hdr; // Legacy faces remain readable.
    std::string cubemap;
    mutable LowMemory::ResourceLease assetLease;
    // Runtime selection stamp. String storage changes only on asset edits, not per frame.
    mutable std::array<std::string, 8> ownedSelection;
    mutable int ownedType = -1;
    mutable bool ownedCompression = true;
    void reconcileAssetSelection() const {
        const std::array<const std::string*, 8> paths{
            &right, &left, &top, &bottom, &front, &back, &hdr, &cubemap};
        bool changed = ownedType != type || ownedCompression != hdrCompression;
        for (unsigned i = 0; i < paths.size(); ++i) {
            changed |= ownedSelection[i] != *paths[i];
        }
        if (!changed) {
            return;
        }
        assetLease = {};
        for (unsigned i = 0; i < paths.size(); ++i) {
            ownedSelection[i] = *paths[i];
        }
        ownedType = type;
        ownedCompression = hdrCompression;
    }
};
inline bool skyboxHDRPath(const std::string& path) {
    if (!materialPathValid(path)) {
        return false;
    }
    if (path.empty()) {
        return true;
    }
    return materialExtensionEquals(path, ".hdr") || materialExtensionEquals(path, ".lehdr");
}
inline bool validSkybox(const Skybox& s) {
    auto color = [](float v) { return std::isfinite(v) && v >= 0 && v <= 100; };
    if (!std::isfinite(s.environmentIntensity) || s.environmentIntensity < 0 ||
        s.environmentIntensity > 5) {
        return false;
    }
    if (s.type < 0 || s.type > 1 || !color(s.color.x) || !color(s.color.y) || !color(s.color.z) ||
        !skyboxHDRPath(s.hdr) ||
        (!s.cubemap.empty() && (!materialPathValid(s.cubemap) ||
                                !materialExtensionEquals(s.cubemap, ".cubemap", false)))) {
        return false;
    }
    for (const auto* path : {&s.right, &s.left, &s.top, &s.bottom, &s.front, &s.back}) {
        if (!materialTexturePath(*path)) {
            return false;
        }
    }
    return true;
}
