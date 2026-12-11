#pragma once
#include "editor/editor_history.hpp"
#include "scene/camera.hpp"
#include "terrain/terrain_editor_settings.hpp"
#include <filesystem>
#include <string_view>

// Compare saved editor content in linear time; no serialization/GPU handles are
// written to disk merely to determine whether the title needs a dirty marker.
inline std::string
projectContentState(World& world,
                    std::string_view source,
                    const OrbitCamera& camera,
                    const Terrains::EditorSettings& terrainEditor = {}) {
    std::string state = sceneSignature(world);
    auto scalar = [&](auto v) { state.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
    scalar(source.size());
    state.append(source.data(), source.size());
    scalar(camera.target.x);
    scalar(camera.target.y);
    scalar(camera.target.z);
    scalar(camera.yaw);
    scalar(camera.pitch);
    scalar(camera.distance);
    scalar(camera.fieldOfView);
    scalar(terrainEditor.tool);
    scalar(terrainEditor.layer);
    scalar(terrainEditor.resolution);
    scalar(terrainEditor.brushShape);
    scalar(terrainEditor.tab);
    scalar(terrainEditor.grassType);
    scalar(terrainEditor.treeType);
    scalar(terrainEditor.radius);
    scalar(terrainEditor.strength);
    scalar(terrainEditor.falloff);
    scalar(terrainEditor.flattenHeight);
    scalar(terrainEditor.terrainSize);
    scalar(terrainEditor.importScale);
    scalar(terrainEditor.importOffset);
    scalar(terrainEditor.resizeSize);
    scalar(terrainEditor.foliageRate);
    scalar(terrainEditor.foliageRandom);
    auto text = [&](const std::string& value) {
        scalar(value.size());
        state.append(value);
    };
    text(terrainEditor.terrainAsset);
    text(terrainEditor.heightmap);
    return state;
}
inline std::string
projectWindowTitle(const std::string& path, bool dirty, const std::string& level = "Untitled") {
    const auto name = path.empty() ? "Untitled" : std::filesystem::path(path).stem().string();
#ifdef _WIN32
    constexpr auto platform = "Windows";
#else
    constexpr auto platform = "Linux";
#endif
    return (level.empty() ? "Untitled" : level) + (dirty ? "*" : "") + " - " + name + " - " +
           platform;
}
