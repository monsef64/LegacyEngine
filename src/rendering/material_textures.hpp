#pragma once
#include "assets/assets.hpp"
#include "core/resource_budget.hpp"
#include "core/upload_progress.hpp"
#include "memory/pending_resource.hpp"
#include "memory/resource_cache.hpp"
#include "memory/resource_lease.hpp"
#include "memory/staging_reservation.hpp"
#include <cstdlib>
#include <future>
#include <map>
#include <set>
#include <string_view>
namespace MaterialTextureDetail {
// Borrow a path + variant suffix without constructing a temporary heap string.
struct KeyView {
    std::string_view path, suffix;
    KeyView(const std::string& s) : path(s) {}
    KeyView(std::string_view p, std::string_view s) : path(p), suffix(s) {}
    std::size_t size() const noexcept {
        return path.size() + suffix.size();
    }
    unsigned char at(std::size_t i) const noexcept {
        return static_cast<unsigned char>(i < path.size() ? path[i] : suffix[i - path.size()]);
    }
};
struct KeyLess {
    using is_transparent = void;
    bool operator()(KeyView a, KeyView b) const noexcept {
        const auto n = std::min(a.size(), b.size());
        for (std::size_t i = 0; i < n; ++i) {
            if (a.at(i) != b.at(i)) {
                return a.at(i) < b.at(i);
            }
        }
        return a.size() < b.size();
    }
};
} // namespace MaterialTextureDetail
class MaterialTextureCache {
    struct Entry {
        int mip = -1;         // -1: legacy decode; >=0: cooked/refined imported image
        unsigned texture = 0; // borrowed GLuint, owned by GPU handle below
        LowMemory::Handle ownership;
        std::uint64_t generation = 0;
        std::size_t bytes = 0;
        std::uint64_t used = 0;
        std::filesystem::file_time_type stamp{};
        std::uintmax_t size = 0;
        std::chrono::steady_clock::time_point checked{};
    };
    std::map<std::string,
             std::pair<std::chrono::steady_clock::time_point, std::string>,
             MaterialTextureDetail::KeyLess>
        failures_;
    std::map<std::string, Entry, MaterialTextureDetail::KeyLess> entries_;
    struct Decoded {
        int mip = -1;
        LowMemory::StagingReservation staging; // outlives pixels on destruction
        using Pixels = std::unique_ptr<unsigned char, void (*)(void*)>;
        Pixels pixels{nullptr, std::free};
        int width = 0, height = 0;
        std::filesystem::file_time_type stamp{};
        std::uintmax_t size = 0;
        bool unchanged = false;
        bool blockCompressed = false;
        unsigned partialTexture = 0;
        std::size_t partialBytes = 0;
        UploadProgress upload;
    };
    struct GpuOwnership;
    std::unique_ptr<GpuOwnership> ownership_; // lazily allocated, render-thread only
    void releaseGpu(Entry&) noexcept;
    std::map<std::string, LowMemory::PendingResource<Decoded>, MaterialTextureDetail::KeyLess>
        pending_;
    void cancelPendingGpu(LowMemory::PendingResource<Decoded>&) noexcept;
    ResourceBudget::Usage trimBudget();
    ResourceBudget::Client budget_{"textures", [this] { return trimBudget(); }};
    int quality_ = -1;
    bool compression_ = false;
    unsigned uploads_ = 0;
    bool waiting_ = false;
    std::size_t bytes_ = 0;
    std::uint64_t frame_ = 0, generation_ = 0;
    std::uint64_t stagingRetryFrame_ = UINT64_MAX;

  public:
    std::size_t gpuBytes() const {
        return bytes_;
    }
    MaterialTextureCache();
    ~MaterialTextureCache();
    void clear();
    void invalidate(const std::vector<std::string>& paths);
    bool streaming() const {
        return waiting_ || !pending_.empty();
    }
    void beginFrame() {
        ++frame_;
        uploads_ = 0;
        waiting_ = false;
    }
    // Completed editor jobs otherwise occupy the bounded admission slots forever
    // when preloading never calls get() for their paths. WorkerPool futures can
    // be discarded without waiting; jobs own their inputs and no GPU resources.
    void discardUnrequested(const std::set<std::string>& paths) {
        for (auto it = pending_.begin(); it != pending_.end();) {
            const auto separator = it->first.rfind('|');
            if ((it->first.substr(separator) != "|scaled" &&
                 it->first.substr(separator) != "|raw") ||
                !paths.count(it->first.substr(0, separator))) {
                cancelPendingGpu(it->second);
                it = pending_.erase(it);
            } else {
                ++it;
            }
        }
        budget_.report({0, bytes_});
    }
    // Protect an entire preload working set before admitting new uploads. Without
    // this, path-order eviction can endlessly cycle through a set over budget.
    void retainForFrame(const std::string& path) {
        for (const auto* suffix : {"|scaled", "|raw"}) {
            const auto it = entries_.find(MaterialTextureDetail::KeyView{path, suffix});
            if (it != entries_.end()) {
                it->second.used = frame_;
            }
        }
    }
    std::uint64_t generation(const std::string& path, bool fullResolution = false) const {
        const auto it = entries_.find(
            MaterialTextureDetail::KeyView{path, fullResolution ? "|full" : "|scaled"});
        return it == entries_.end() ? 0 : it->second.generation;
    }
    void retainTexture(LowMemory::ResourceLease&,
                       const std::string& path,
                       bool fullResolution = false,
                       bool allowCompression = true);
    // Retain only already-resident variants; this never starts decoding/upload.
    void retainMaterial(LowMemory::ResourceLease&,
                        const std::string& diffuse,
                        const std::string& normal,
                        const std::string& lightmap,
                        const std::string& indirect);
    unsigned get(const AssetManager& assets,
                 const std::string& path,
                 std::string& error,
                 bool fullResolution = false,
                 bool waitForReady = true,
                 bool allowCompression = true);
};
