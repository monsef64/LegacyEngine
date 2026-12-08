#pragma once
#include "assets/assets.hpp"
#include "core/resource_budget.hpp"
#include "core/upload_progress.hpp"
#include "memory/pending_resource.hpp"
#include "memory/staging_reservation.hpp"
#include "rendering/gl_object_cache.hpp"
#include "rendering/skybox.hpp"
#include <future>
#include <vector>
struct SkyboxDecoded {
    LowMemory::StagingReservation staging; // destroyed after image buffers
    struct Image {
        int width = 0, height = 0;
        std::vector<unsigned char> bytes;
        std::vector<float> floats;
    };
    std::vector<Image> images;
    std::vector<std::string> paths;
    std::string stamp;
    Vec3 ambient{1, 1, 1};
};
class SkyboxRenderer {
    unsigned program_ = 0, vao_ = 0, texture_ = 0;
    std::unique_ptr<GlObjectCache> objects_;
    LowMemory::Handle programOwner_, vaoOwner_, textureOwner_;
    unsigned partialTexture_ = 0;
    std::size_t uploadFace_ = 0, allocatedBytes_ = 0;
    UploadProgress uploadProgress_;
    ResourceBudget::Client budget_{"skybox",
                                   [this] { return ResourceBudget::Usage{0, allocatedBytes_}; }};
    void releaseTexture() noexcept;
    std::string signature_, requestKey_;
    std::filesystem::path selectionRoot_;
    std::array<std::string, 8> selectionPaths_;
    int selectionType_ = -1;
    std::vector<std::string> dependencies_;
    std::optional<LowMemory::PendingResource<SkyboxDecoded>> pending_;
    bool ready_ = false;
    int inverseLocation_ = -1, tintLocation_ = -1, opacityLocation_ = -1;
    int textureLocation_ = -1, hdrLocation_ = -1;
    std::chrono::steady_clock::time_point checked_{};
    bool loaded_ = false;
    Vec3 ambient_{1, 1, 1};

  public:
    std::string error;
    bool ready() const {
        return ready_;
    }
    Vec3 ambient() const {
        return ambient_;
    }
    unsigned texture() const {
        return loaded_ ? texture_ : 0;
    }
    bool init();
    bool prepare(const Skybox& sky, const AssetManager& assets);
    void clear();
    void invalidate(const std::vector<std::string>& paths) {
        for (const auto& dependency : dependencies_) {
            if (AssetChanges::matches(dependency, paths)) {
                clear();
                return;
            }
        }
        for (const auto& selected : selectionPaths_) {
            if (AssetChanges::matches(selected, paths)) {
                clear();
                return;
            }
        }
    }
    void shutdown();
    void draw(const Skybox& sky, const AssetManager& assets, const Mat4& vp, float opacity = 1);
};
