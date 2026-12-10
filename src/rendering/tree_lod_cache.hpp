#pragma once
#include "core/worker_pool.hpp"
#include "models/model_asset.hpp"
#include "models/tree_lod.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <map>
#include <optional>

// Per-renderer GPU ownership; CPU bake/cache work runs on the shared worker pool.
class TreeLodCache {
    struct Entry {
        std::future<TreeLodMeshes> pending;
        std::optional<TreeLodMeshes> ready;
        std::array<MeshHandle, 3> meshes{};
        std::array<LowMemory::ResourceLease, 3> leases;
        bool requested = false, failed = false;
        std::uint64_t touched = 0;
    };
    std::map<std::string, Entry> entries_;
    std::filesystem::path root_;
    unsigned revision_ = ~0u;
    std::uint64_t frame_ = 0;
    int uploads_ = 0, jobs_ = 0;

  public:
    void clear() {
        entries_.clear();
    }
    void begin(const AssetManager& assets) {
        if (root_ != assets.root) {
            clear();
            root_ = assets.root;
            revision_ = modelAssetRevision;
        } else if (revision_ != modelAssetRevision) {
            std::vector<std::string> paths;
            if (!AssetChanges::since(revision_, assets.root, paths)) {
                clear();
            } else {
                for (auto it = entries_.begin(); it != entries_.end();) {
                    if (AssetChanges::matches(it->first, paths)) {
                        it = entries_.erase(it);
                    } else {
                        ++it;
                    }
                }
            }
            revision_ = modelAssetRevision;
        }
        ++frame_;
        uploads_ = 1;
        jobs_ = 1;
        while (entries_.size() > 128) {
            auto oldest = std::min_element(
                entries_.begin(), entries_.end(), [](const auto& a, const auto& b) {
                    return a.second.touched < b.second.touched;
                });
            entries_.erase(oldest);
        }
    }
    template <class Upload, class Retain>
    MeshHandle select(const AssetManager& assets,
                      const std::string& path,
                      MeshHandle original,
                      float relativeDistance,
                      Upload upload,
                      Retain retain) {
        if (path.empty() || !modelAsset(path) || relativeDistance < 10) {
            return original;
        }
        auto& entry = entries_[path];
        entry.touched = frame_;
        if (entry.failed) {
            return original;
        }
        if (!entry.requested && jobs_ > 0) {
            // Parentheses avoid a GCC 12 frontend ICE on braced std::array temporaries here.
            auto job = WorkerPool::shared().submit([assets, path] {
                const auto doc = modelMetadata(assets, path);
                if (doc->at("version") != 1 ||
                    (doc->contains("bones") && !doc->at("bones").empty())) {
                    return TreeLodMeshes();
                }
                if (!doc->contains("vertices") || doc->at("vertices").size() > 300000) {
                    return TreeLodMeshes();
                }
                const auto source = loadModelAsset(assets, path);
                const auto cache =
                    (assets.root.filename() == "Assets" ? assets.root.parent_path() : assets.root) /
                    ".cache/tree-lods";
                return bakeTreeLODs(source, cache);
            });
            if (job) {
                entry.pending = std::move(*job);
                entry.requested = true;
                --jobs_;
            }
        }
        try {
            if (entry.pending.valid() &&
                entry.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                entry.ready = entry.pending.get();
            }
            if (entry.ready && uploads_ > 0) {
                for (int level = 2; level >= 0; --level) {
                    auto& mesh = (*entry.ready)[level];
                    if (mesh.vertices.empty()) {
                        continue;
                    }
                    entry.meshes[level] = upload(mesh);
                    entry.leases[level] = retain(entry.meshes[level]);
                    mesh.vertices.clear();
                    mesh.vertices.shrink_to_fit();
                    --uploads_;
                    break;
                }
                bool any = false;
                for (const auto& mesh : *entry.ready) {
                    any |= !mesh.vertices.empty();
                }
                if (!any) {
                    entry.ready.reset();
                }
            }
        } catch (const std::exception&) {
            entry.failed = true;
            return original;
        }
        const int wanted = relativeDistance >= 60 ? 2 : relativeDistance >= 25 ? 1 : 0;
        for (int i = wanted; i >= 0; --i) {
            if (entry.leases[i]) {
                return entry.meshes[i];
            }
        }
        return original;
    }
};
