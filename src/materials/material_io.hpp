#pragma once
#include "assets/assets.hpp"
#include "core/worker_pool.hpp"
#include "materials/material.hpp"
#include "memory/tracked_allocator.hpp"
#include "project/json_io.hpp"
#include <map>
#include <memory>
inline bool materialAsset(const std::string& path) {
    return materialPathValid(path) && AssetManager::extension(path) == ".mat";
}
inline Json materialJson(const MaterialProperties& p) {
    if (!validMaterial(p)) {
        throw std::runtime_error("Invalid material properties");
    }
    return {{"format", "LegacyEngineMaterial"},
            {"version", 1},
            {"shader",
             p.shader == 5   ? "Trees"
             : p.shader == 4 ? "Stochastic Texture Sampling"
             : p.shader == 3 ? "Diffuse Reflection"
             : p.shader == 2 ? "Diffuse Transparent"
             : p.shader == 1 ? "Diffuse Bumped"
                             : "Diffuse"},
            {"color", {p.color.x, p.color.y, p.color.z}},
            {"alpha", p.alpha},
            {"texture", p.texture},
            {"normalMap", p.normalMap},
            {"normalStrength", p.normalStrength},
            {"tiling", {p.tilingX, p.tilingY}},
            {"specular", p.specular}};
}
inline MaterialProperties parseMaterial(const Json& json) {
    if (json.at("format") != "LegacyEngineMaterial" || json.at("version") != 1) {
        throw std::runtime_error("Invalid material file");
    }
    MaterialProperties p;
    auto shader = json.at("shader").get<std::string>();
    if (shader == "Bumped Diffuse") {
        shader = "Diffuse Bumped";
    }
    if (shader != "Diffuse" && shader != "Diffuse Bumped" && shader != "Diffuse Transparent" &&
        shader != "Diffuse Reflection" && shader != "Stochastic Texture Sampling" &&
        shader != "Trees") {
        throw std::runtime_error("Unknown material shader");
    }
    p.shader = shader == "Trees"                         ? 5
               : shader == "Stochastic Texture Sampling" ? 4
               : shader == "Diffuse Reflection"          ? 3
               : shader == "Diffuse Transparent"         ? 2
                                                         : shader == "Diffuse Bumped";
    const auto& color = json.at("color");
    const auto& tiling = json.at("tiling");
    if (!color.is_array() || color.size() != 3 || !tiling.is_array() || tiling.size() != 2) {
        throw std::runtime_error("Invalid material vectors");
    }
    p.color = {color[0].get<float>(), color[1].get<float>(), color[2].get<float>()};
    p.tilingX = tiling[0].get<float>();
    p.tilingY = tiling[1].get<float>();
    p.texture = json.at("texture").get<std::string>();
    p.normalMap = json.at("normalMap").get<std::string>();
    p.normalStrength = json.at("normalStrength").get<float>();
    p.specular = json.at("specular").get<float>();
    p.alpha = json.value("alpha", 1.f);
    if (!validMaterial(p)) {
        throw std::runtime_error("Invalid material properties");
    }
    return p;
}
inline MaterialProperties loadMaterial(const AssetManager& assets, const std::string& path) {
    if (!materialAsset(path)) {
        throw std::runtime_error("Expected a project .mat asset");
    }
    return parseMaterial(readJsonFile(assets.resolve(path), 64 * 1024, path));
}
inline void
saveMaterial(const AssetManager& assets, const std::string& path, const MaterialProperties& p) {
    if (!materialAsset(path)) {
        throw std::runtime_error("Expected a project .mat asset");
    }
    writeJsonFile(assets.resolve(path), materialJson(p));
}
inline std::string createMaterial(const AssetManager& assets, const std::string& folder = "") {
    auto relative = (std::filesystem::path(folder) / "NewMaterial.mat").generic_string();
    int suffix = 2;
    while (std::filesystem::exists(assets.resolve(relative))) {
        relative =
            (std::filesystem::path(folder) / ("NewMaterial (" + std::to_string(suffix++) + ").mat"))
                .generic_string();
    }
    saveMaterial(assets, relative, MaterialProperties{});
    return relative;
}
class MaterialAssetCache {
    struct Loaded {
        std::shared_ptr<const MaterialProperties> properties;
        std::filesystem::file_time_type modified{};
        std::uintmax_t bytes = 0;
        bool immutable = false;
    };
    struct Entry {
        std::shared_ptr<const MaterialProperties> properties;
        std::filesystem::file_time_type modified{};
        std::uintmax_t bytes = 0;
        std::chrono::steady_clock::time_point checked{};
        bool valid = false;
        std::uint64_t touched = 0;
        std::future<Loaded> pending;
        bool immutable = false;
        std::string error;
    };
    using Node = std::pair<const std::string, Entry>;
    std::map<std::string,
             Entry,
             std::less<std::string>,
             LowMemory::TrackedAllocator<Node, LowMemory::Tag::Materials>>
        entries_;
    std::uint64_t clock_ = 0;

  public:
    void clear() {
        entries_.clear();
    }
    void invalidate(const std::vector<std::string>& paths) {
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (AssetChanges::matches(it->first, paths)) {
                it = entries_.erase(it);
            } else {
                ++it;
            }
        }
    }
    std::shared_ptr<const MaterialProperties> acquire(const AssetManager& assets,
                                                      const std::string& path) {
        if (entries_.size() >= 1024 && !entries_.count(path)) {
            auto oldest = entries_.end();
            for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                if (it->second.properties.use_count() <= 1 &&
                    (oldest == entries_.end() || it->second.touched < oldest->second.touched)) {
                    oldest = it;
                }
            }
            if (oldest == entries_.end()) {
                throw std::runtime_error("Material cache active set exceeds 1024 assets");
            }
            entries_.erase(oldest);
        }
        auto& entry = entries_[path];
        entry.touched = ++clock_;
        auto now = std::chrono::steady_clock::now();
        if (entry.valid && now - entry.checked < std::chrono::milliseconds(250)) {
            return entry.properties;
        }
        const auto file = assetContainerPath(assets.resolve(path));
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(file, ec);
        if (ec) {
            throw std::runtime_error("Material asset is missing or inaccessible: " + path);
        }
        const auto bytes = std::filesystem::file_size(file, ec);
        if (ec) {
            throw std::runtime_error("Cannot read material asset: " + path);
        }
        entry.checked = now;
        if (!entry.valid || entry.modified != stamp || entry.bytes != bytes) {
            auto loaded = loadMaterial(assets, path);
            entry.properties = std::allocate_shared<const MaterialProperties>(
                LowMemory::TrackedAllocator<MaterialProperties, LowMemory::Tag::Materials>{},
                std::move(loaded));
            entry.modified = stamp;
            entry.bytes = bytes;
            entry.valid = true;
        }
        return entry.properties;
    }
    // Render-thread lookup: no resolve/stat/decrypt/parse work on this caller.
    // Old immutable values stay usable during refresh; a cold miss returns null.
    // Workers own a copy of AssetManager, retaining mounted package/key lifetime.
    std::shared_ptr<const MaterialProperties> request(const AssetManager& assets,
                                                      const std::string& path) {
        auto found = entries_.find(path);
        if (found == entries_.end()) {
            if (entries_.size() >= 1024) {
                auto oldest = entries_.end();
                for (auto it = entries_.begin(); it != entries_.end(); ++it) {
                    if (!it->second.pending.valid() && it->second.properties.use_count() <= 1 &&
                        (oldest == entries_.end() || it->second.touched < oldest->second.touched)) {
                        oldest = it;
                    }
                }
                if (oldest == entries_.end()) {
                    return {};
                }
                entries_.erase(oldest);
            }
            found = entries_.try_emplace(path).first;
        }
        auto& entry = found->second;
        entry.touched = ++clock_;
        const auto now = std::chrono::steady_clock::now();
        if (entry.pending.valid() &&
            entry.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto loaded = entry.pending.get();
                entry.properties = std::move(loaded.properties);
                entry.modified = loaded.modified;
                entry.bytes = loaded.bytes;
                entry.immutable = loaded.immutable;
                entry.valid = true;
                entry.error.clear();
            } catch (const std::exception& error) {
                entry.error = error.what();
            }
            entry.checked = now;
        }
        if (!entry.pending.valid() && !(entry.valid && entry.immutable) &&
            (entry.checked.time_since_epoch().count() == 0 ||
             now - entry.checked >= std::chrono::milliseconds(250))) {
            // Submission rejection is throttled too: a busy pool must not cause
            // packaged-task/path-copy allocation attempts on every draw call.
            entry.checked = now;
            auto job = WorkerPool::shared().submit([assets,
                                                    path,
                                                    previous = entry.properties,
                                                    stamp = entry.modified,
                                                    bytes = entry.bytes]() -> Loaded {
                const auto file = assetContainerPath(assets.resolve(path));
                std::error_code ec;
                const auto modified = std::filesystem::last_write_time(file, ec);
                if (ec) {
                    throw std::runtime_error("Material asset is missing: " + path);
                }
                const auto size = std::filesystem::file_size(file, ec);
                if (ec) {
                    throw std::runtime_error("Cannot read material asset: " + path);
                }
                auto properties = previous;
                if (!properties || stamp != modified || bytes != size) {
                    auto parsed = loadMaterial(assets, path);
                    properties = std::allocate_shared<const MaterialProperties>(
                        LowMemory::TrackedAllocator<MaterialProperties,
                                                    LowMemory::Tag::Materials>{},
                        std::move(parsed));
                }
                return {std::move(properties), modified, size, bool(assets.runtimeBacking())};
            });
            if (job) {
                entry.pending = std::move(*job);
            }
        }
        return entry.properties;
    }
    bool streaming() const {
        for (const auto& item : entries_) {
            if (item.second.pending.valid()) {
                return true;
            }
        }
        return false;
    }
    const std::string& requestError(const std::string& path) const {
        static const std::string empty;
        const auto found = entries_.find(path);
        return found == entries_.end() ? empty : found->second.error;
    }
    MaterialProperties get(const AssetManager& assets, const std::string& path) {
        return *acquire(assets, path);
    }
};
