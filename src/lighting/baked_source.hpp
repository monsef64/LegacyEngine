#pragma once
#include "assets/assets.hpp"
#include "project/json_io.hpp"
#include <chrono>
#include <map>
#include <set>

namespace Lighting {
// A static source with a published bake is baked-only, not a mixed light.
// Check the authored snapshot, not today's scene fingerprint: moving an object
// must not resurrect a baked light in the realtime pass.
class BakedSourceCache {
    struct Entry {
        std::chrono::steady_clock::time_point checked{};
        bool accepted = false;
    };
    std::filesystem::path root_;
    std::map<std::string, Entry> entries_;

  public:
    bool accepted(const AssetManager& assets, const LightSettings& light) {
        if (light.mode != 1 || light.bake.empty() || light.bake == "@legacy") {
            return false;
        }
        if (root_ != assets.root) {
            root_ = assets.root;
            entries_.clear();
        }
        if (entries_.size() >= 256 && !entries_.count(light.bake)) {
            entries_.clear();
        }
        auto& entry = entries_[light.bake];
        const auto now = std::chrono::steady_clock::now();
        if (entry.checked.time_since_epoch().count() != 0 &&
            now - entry.checked < std::chrono::seconds(1)) {
            return entry.accepted;
        }
        entry.checked = now;
        entry.accepted = false;
        try {
            const auto manifest = readJsonFile(assets.resolve(light.bake), 4 * 1024 * 1024);
            const int version = manifest.at("version").get<int>();
            if (manifest.at("format") != "LegacyEngineLightmapBake" || version < 3 || version > 5 ||
                manifest.value("staticLights", 0) <= 0) {
                return false;
            }
            const auto& objects = manifest.at("objects");
            if (!objects.is_array() || objects.empty() || objects.size() > 10000) {
                return false;
            }
            std::set<std::string> checked;
            for (const auto& object : objects) {
                const auto atlas = object.at("atlas").get<std::string>();
                if (atlas.empty() || object.at("grid").get<int>() <= 0) {
                    return false;
                }
                if (checked.insert(atlas).second) {
                    const auto file = assets.resolve(atlas);
                    if (!std::filesystem::is_regular_file(file) ||
                        std::filesystem::file_size(file) == 0) {
                        return false;
                    }
                }
            }
            entry.accepted = true;
        } catch (const std::exception&) {
            // Missing/unreadable manifests or direct atlases use the existing
            // realtime fallback; an arbitrary nonempty bake string is not enough.
        }
        return entry.accepted;
    }
};
} // namespace Lighting
