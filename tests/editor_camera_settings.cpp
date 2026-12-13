#include "project/rendering_settings.hpp"
#include "scene/camera.hpp"
#include <cassert>
#include <chrono>
#include <cmath>
#include <filesystem>

int main() {
    OrbitCamera camera;
    const auto perspective200 = camera.projection(1.5f);
    camera.farDistance = 500.f;
    const auto perspective500 = camera.projection(1.5f);
    assert(std::abs(perspective200.m[10] - perspective500.m[10]) > .00001f);
    assert(std::abs(perspective200.m[14] - perspective500.m[14]) > .00001f);
    camera.orthographic = true;
    const auto orthographic500 = camera.projection(1.5f);
    camera.farDistance = 1000.f;
    const auto orthographic1000 = camera.projection(1.5f);
    assert(std::abs(orthographic500.m[10] - orthographic1000.m[10]) > .00001f);
    assert(std::abs(orthographic500.m[14] - orthographic1000.m[14]) > .00001f);

    const auto root = std::filesystem::temp_directory_path() /
                      ("legacy-rendering-" + std::to_string(
                           std::chrono::steady_clock::now().time_since_epoch().count()));
    AssetManager assets;
    assets.root = root / "Assets";
    RenderingSettings settings;
    settings.editorCameraFar = 537.5f;
    settings.save(assets);
    const auto saved = readJsonFile(RenderingSettings::file(assets), 4096);
    assert(saved.at("version") == 12 && saved.at("editorCameraFar") == 537.5f);

    RenderingSettings loaded;
    loaded.load(assets, false, false);
    assert(loaded.error.empty() && std::abs(loaded.editorCameraFar - 537.5f) < .001f);

    writeJsonFile(RenderingSettings::file(assets),
                  Json{{"version", 11},
                       {"vsync", true},
                       {"textureQuality", 0},
                       {"animationThrottling", false},
                       {"textureCompression", false},
                       {"shadowMode", 0},
                       {"shadowResolution", 1024},
                       {"softShadows", false}});
    loaded.root.clear();
    loaded.load(assets, false, false);
    assert(loaded.error.empty() && loaded.editorCameraFar == 200.f);

    writeJsonFile(RenderingSettings::file(assets),
                  Json{{"version", 12}, {"vsync", true}, {"editorCameraFar", 1000001.f}});
    loaded.root.clear();
    loaded.load(assets, false, false);
    assert(!loaded.error.empty() && loaded.editorCameraFar == 200.f);
    std::filesystem::remove_all(root);
}
