#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace Terrains {

// Project-scoped controls for the terrain editor. Interaction state such as the
// active stroke, panel visibility, current selection, and error messages is not
// persisted; these values describe the reusable editing tools themselves.
struct EditorSettings {
    int tool = 0;
    int layer = 0;
    int resolution = 1;
    int brushShape = 0;
    int tab = 0;
    int grassType = 0;
    int treeType = 0;
    float radius = 5.f;
    float strength = 5.f;
    float falloff = .5f;
    float flattenHeight = 0.f;
    float terrainSize = 128.f;
    float importScale = 50.f;
    float importOffset = 0.f;
    float resizeSize = 128.f;
    float foliageRate = 100.f;
    std::uint32_t foliageRandom = 1337;
    std::string terrainAsset;
    std::string heightmap;
};

inline bool validEditorPath(const std::string& value) {
    return value.size() <= 4096 && value.find('\0') == std::string::npos;
}

inline bool validEditorSettings(const EditorSettings& value) {
    auto finiteRange = [](float v, float lo, float hi) {
        return std::isfinite(v) && v >= lo && v <= hi;
    };
    return value.tool >= 0 && value.tool <= 4 && value.layer >= 0 && value.layer <= 3 &&
           value.resolution >= 0 && value.resolution <= 2 && value.brushShape >= 0 &&
           value.brushShape < 15 && value.tab >= 0 && value.tab <= 2 && value.grassType >= 0 &&
           value.grassType < 16 && value.treeType >= 0 && value.treeType < 16 &&
           finiteRange(value.radius, .1f, 500.f) && finiteRange(value.strength, .01f, 100.f) &&
           finiteRange(value.falloff, 0.f, 1.f) &&
           finiteRange(value.flattenHeight, -10000.f, 10000.f) &&
           finiteRange(value.terrainSize, 1.f, 10000.f) &&
           finiteRange(value.importScale, 0.f, 10000.f) &&
           finiteRange(value.importOffset, -10000.f, 10000.f) &&
           finiteRange(value.resizeSize, 1.f, 10000.f) &&
           finiteRange(value.foliageRate, 1.f, 5000.f) && value.foliageRandom != 0 &&
           validEditorPath(value.terrainAsset) && validEditorPath(value.heightmap);
}

inline EditorSettings sanitizeEditorSettings(EditorSettings value) {
    value.tool = std::clamp(value.tool, 0, 4);
    value.layer = std::clamp(value.layer, 0, 3);
    value.resolution = std::clamp(value.resolution, 0, 2);
    value.brushShape = std::clamp(value.brushShape, 0, 14);
    value.tab = std::clamp(value.tab, 0, 2);
    value.grassType = std::clamp(value.grassType, 0, 15);
    value.treeType = std::clamp(value.treeType, 0, 15);
    auto finiteClamp = [](float v, float fallback, float lo, float hi) {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
    };
    value.radius = finiteClamp(value.radius, 5.f, .1f, 500.f);
    value.strength = finiteClamp(value.strength, 5.f, .01f, 100.f);
    value.falloff = finiteClamp(value.falloff, .5f, 0.f, 1.f);
    value.flattenHeight = finiteClamp(value.flattenHeight, 0.f, -10000.f, 10000.f);
    value.terrainSize = finiteClamp(value.terrainSize, 128.f, 1.f, 10000.f);
    value.importScale = finiteClamp(value.importScale, 50.f, 0.f, 10000.f);
    value.importOffset = finiteClamp(value.importOffset, 0.f, -10000.f, 10000.f);
    value.resizeSize = finiteClamp(value.resizeSize, value.terrainSize, 1.f, 10000.f);
    value.foliageRate = finiteClamp(value.foliageRate, 100.f, 1.f, 5000.f);
    if (value.foliageRandom == 0) {
        value.foliageRandom = 1;
    }
    if (!validEditorPath(value.terrainAsset)) {
        value.terrainAsset.clear();
    }
    if (!validEditorPath(value.heightmap)) {
        value.heightmap.clear();
    }
    return value;
}

inline bool operator==(const EditorSettings& a, const EditorSettings& b) {
    return a.tool == b.tool && a.layer == b.layer && a.resolution == b.resolution &&
           a.brushShape == b.brushShape && a.tab == b.tab && a.grassType == b.grassType &&
           a.treeType == b.treeType && a.radius == b.radius && a.strength == b.strength &&
           a.falloff == b.falloff && a.flattenHeight == b.flattenHeight &&
           a.terrainSize == b.terrainSize && a.importScale == b.importScale &&
           a.importOffset == b.importOffset && a.resizeSize == b.resizeSize &&
           a.foliageRate == b.foliageRate && a.foliageRandom == b.foliageRandom &&
           a.terrainAsset == b.terrainAsset && a.heightmap == b.heightmap;
}

inline bool operator!=(const EditorSettings& a, const EditorSettings& b) {
    return !(a == b);
}

} // namespace Terrains
