#include "rendering/material_textures.hpp"
#include "core/streaming_budget.hpp"
#include "core/worker_pool.hpp"
#include "materials/material.hpp"
#include "memory/tracked_allocator.hpp"
#include "project/json_io.hpp"
#include "rendering/graphics_context.hpp"
#include "rendering/texture_quality.hpp"
#include "rendering/texture_upload.hpp"
#include <SDL3/SDL.h>
#include <cstring>
#include <glad/gl.h>
#include <memory>
#include <stb_image.h>
// Existing path/hot-reload lookup stays compatible; GPU ownership is now the
// fixed-capacity reference-counted low-memory cache. Never free borrowed GLuints.
struct MaterialTextureCache::GpuOwnership {
    LowMemory::Arena scratch{LowMemory::coreBudget(), LowMemory::Tag::Core, 64};
    static LowMemory::LoadResult
    unusedLoad(void*, LowMemory::ResourceKey, LowMemory::Payload&, LowMemory::Arena&) noexcept {
        return LowMemory::LoadResult::Failed;
    }
    static void destroy(void*, LowMemory::ResourceKey, LowMemory::Payload& payload) noexcept {
        auto texture = static_cast<GLuint>(payload.object);
        if (texture && GraphicsContext::current()) {
            glDeleteTextures(1, &texture);
        }
        payload = {};
    }
    LowMemory::ResourceCache cache{LowMemory::coreBudget(), scratch, 128, unusedLoad, destroy};
    std::uint32_t serial = 0;
    std::shared_ptr<LowMemory::LeaseDomain> domain;
    ~GpuOwnership() {
        if (domain) {
            domain->invalidate();
        }
    }
};
MaterialTextureCache::MaterialTextureCache() = default;
MaterialTextureCache::~MaterialTextureCache() {
    clear();
}
void MaterialTextureCache::releaseGpu(Entry& entry) noexcept {
    if (ownership_ && entry.ownership) {
        ownership_->cache.release(entry.ownership);
        // One retired entry, at most one GL delete. Active path entries stay pinned.
        ownership_->cache.pump(1);
    }
    entry.ownership = {};
    entry.texture = 0;
}
void MaterialTextureCache::retainTexture(LowMemory::ResourceLease& lease,
                                         const std::string& path,
                                         bool fullResolution,
                                         bool allowCompression) {
    if (!ownership_ || path.empty()) {
        lease = {};
        return;
    }
    const auto it = entries_.find(MaterialTextureDetail::KeyView{path,
                                                                 fullResolution     ? "|full"
                                                                 : allowCompression ? "|scaled"
                                                                                    : "|raw"});
    if (it == entries_.end()) {
        lease = {};
        return;
    }
    auto& domain = ownership_->domain;
    const auto h = it->second.ownership;
    if (lease.matches(domain, h.value)) {
        return;
    }
    if (!domain) {
        domain = std::allocate_shared<LowMemory::LeaseDomain>(
            LowMemory::TrackedAllocator<LowMemory::LeaseDomain, LowMemory::Tag::Core>{});
        domain->cache = &ownership_->cache;
    }
    lease = LowMemory::ResourceLease(domain, {h, {}, {}, {}}, h.value);
}
void MaterialTextureCache::retainMaterial(LowMemory::ResourceLease& lease,
                                          const std::string& diffuse,
                                          const std::string& normal,
                                          const std::string& lightmap,
                                          const std::string& indirect) {
    if (!ownership_) {
        lease = {};
        return;
    }
    auto find = [&](const std::string& path, const char* suffix) {
        const auto it = entries_.find(MaterialTextureDetail::KeyView{path, suffix});
        return it == entries_.end() ? LowMemory::Handle{} : it->second.ownership;
    };
    const std::array<LowMemory::Handle, 4> handles = {find(diffuse, "|scaled"),
                                                      find(normal, "|raw"),
                                                      find(lightmap, "|full"),
                                                      find(indirect, "|full")};
    if (!handles[0] && !handles[1] && !handles[2] && !handles[3]) {
        lease = {};
        return;
    }
    auto& domain = ownership_->domain;
    if (lease.matchesHandles(domain, handles)) {
        return;
    }
    if (!domain) {
        domain = std::allocate_shared<LowMemory::LeaseDomain>(
            LowMemory::TrackedAllocator<LowMemory::LeaseDomain, LowMemory::Tag::Core>{});
        domain->cache = &ownership_->cache;
    }
    lease = LowMemory::ResourceLease(domain, handles, 0);
}
ResourceBudget::Usage MaterialTextureCache::trimBudget() {
    // A texture used in the current cache frame (including preload working sets)
    // cannot disappear underneath a draw packet.
    auto oldest = entries_.end();
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->second.used != frame_ &&
            (!ownership_ || ownership_->cache.references(it->second.ownership) <= 1) &&
            (oldest == entries_.end() || it->second.used < oldest->second.used)) {
            oldest = it;
        }
    }
    if (oldest != entries_.end() && GraphicsContext::current()) {
        releaseGpu(oldest->second);
        bytes_ -= oldest->second.bytes;
        entries_.erase(oldest);
    }
    return {0, bytes_};
}
void MaterialTextureCache::cancelPendingGpu(LowMemory::PendingResource<Decoded>& pending) noexcept {
    auto* image = pending.retained();
    if (image && image->partialTexture) {
        glDeleteTextures(1, &image->partialTexture);
        bytes_ -= image->partialBytes;
        image->partialTexture = 0;
        image->partialBytes = 0;
    }
}
void MaterialTextureCache::clear() {
    // packaged-task futures do not wait on abandoned CPU jobs. Jobs capture only
    // path/root/value snapshots, so a project switch cannot publish stale data.
    for (auto& entry : pending_) {
        cancelPendingGpu(entry.second);
    }
    pending_.clear();
    waiting_ = false;
    for (auto& p : entries_) {
        releaseGpu(p.second);
    }
    entries_.clear();
    ownership_.reset();
    failures_.clear();
    bytes_ = 0;
    budget_.report({});
}
unsigned MaterialTextureCache::get(const AssetManager& assets,
                                   const std::string& path,
                                   std::string& error,
                                   bool fullResolution,
                                   bool waitForReady,
                                   bool allowCompression) {
    if (quality_ != TextureQuality::current() || compression_ != TextureQuality::compression) {
        clear();
        quality_ = TextureQuality::current();
        compression_ = TextureQuality::compression;
    }
    if (path.empty()) {
        return 0;
    }
    const MaterialTextureDetail::KeyView view{path,
                                              fullResolution     ? "|full"
                                              : allowCompression ? "|scaled"
                                                                 : "|raw"};
    const auto cached = entries_.find(view);
    const auto lookupTime = std::chrono::steady_clock::now();
    if (cached != entries_.end() &&
        (cached->second.mip < 0 || cached->second.mip <= (fullResolution ? 0 : quality_)) &&
        lookupTime - cached->second.checked < std::chrono::seconds(1) &&
        pending_.find(view) == pending_.end() && failures_.find(view) == failures_.end()) {
        cached->second.used = frame_;
        return cached->second.texture;
    }
    const std::string cacheKey = path + (fullResolution     ? "|full"
                                         : allowCompression ? "|scaled"
                                                            : "|raw");
    auto found = entries_.find(cacheKey);
    auto resident = [&] { return found == entries_.end() ? 0u : found->second.texture; };
    const auto now = std::chrono::steady_clock::now();
    if (found != entries_.end()) {
        found->second.used = frame_;
    }
    const auto failure = failures_.find(cacheKey);
    if (failure != failures_.end() && now - failure->second.first < std::chrono::seconds(1)) {
        error = failure->second.second;
        return resident();
    }
    try {
        auto pending = pending_.find(cacheKey);
        if (pending != pending_.end()) {
            if (pending->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready ||
                (!waitForReady && uploads_ >= 1)) {
                waiting_ = true;
                return resident();
            }
            auto& image = pending->second.get();
            if (image.unchanged && found != entries_.end()) {
                found->second.checked = now;
                pending_.erase(cacheKey);
                return resident();
            }
            if (!image.pixels) {
                pending_.erase(cacheKey);
                return resident();
            }
            std::size_t cost = 0;
            for (int w = image.width, h = image.height;;
                 w = std::max(1, w / 2), h = std::max(1, h / 2)) {
                cost += std::size_t(w) * h * 4;
                if (w == 1 && h == 1) {
                    break;
                }
            }
            TextureCopyRegion region;
            BlockTextureCopyRegion blockRegion;
            if (image.partialTexture) {
                if (image.blockCompressed) {
                    blockRegion = blockTextureCopyRegion(image.upload, image.width, image.height);
                } else {
                    region = textureCopyRegion(image.upload, image.width, image.height);
                }
            }
            Streaming::Work streamWork(image.blockCompressed ? blockRegion.chargeBytes
                                                             : region.bytes);
            const auto additional = image.partialTexture ? 0 : cost;
            // Slot count is structural (generation-checked GPU handles), not
            // a byte-residency budget. Reuse unowned slots when the table fills.
            while (found == entries_.end() && entries_.size() >= 128) {
                const auto before = bytes_;
                if (budget_.reclaim().gpu >= before) {
                    throw std::runtime_error("Material texture cache active set exceeds budget");
                }
            }
            for (;;) {
                const auto before = bytes_;
                budget_.report({0, before});
                try {
                    budget_.admit({0, before + additional});
                    break;
                } catch (const ResourceBudget::Deferred&) {
                    throw;
                } catch (const std::runtime_error&) {
                    if (budget_.reclaim().gpu >= before) {
                        throw;
                    }
                }
            }
            if (!ownership_) {
                ownership_ = std::make_unique<GpuOwnership>();
            }
            Entry entry;
            entry.mip = image.mip;
            // Exception-safe handoff: upload failures or map allocation failures
            // destroy only this new texture, never leave an orphaned GPU handle.
            struct UploadGuard {
                MaterialTextureCache* owner;
                Entry& entry;
                bool published = false;
                ~UploadGuard() {
                    if (!published) {
                        if (entry.ownership) {
                            owner->releaseGpu(entry);
                        } else if (entry.texture) {
                            glDeleteTextures(1, &entry.texture);
                        }
                    }
                }
            } guard{this, entry};
            if (image.partialTexture) {
                entry.texture = image.partialTexture;
                guard.published = true; // pending result owns this partial texture
            }
            entry.generation = ++generation_;
            entry.bytes = cost;
            entry.used = frame_;
            entry.checked = now;
            entry.stamp = image.stamp;
            entry.size = image.size;
            bool supported = false;
            if (!image.partialTexture) {
                glGenTextures(1, &entry.texture);
                glBindTexture(GL_TEXTURE_2D, entry.texture);
                // Only use an explicitly advertised block format; unsupported drivers
                // retain RGBA8. Never apply lossy BC3 to normal/data maps.
                constexpr GLint bc3 = 0x83F3; // GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
                if (compression_ && allowCompression && !fullResolution && image.width >= 4 &&
                    image.height >= 4 && image.width % 4 == 0 && image.height % 4 == 0) {
                    GLint count = 0;
                    glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &count);
                    if (count > 0 && count < 4096) {
                        std::vector<GLint> formats(count);
                        glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats.data());
                        supported = std::find(formats.begin(), formats.end(), bc3) != formats.end();
                    }
                }
                glTexImage2D(GL_TEXTURE_2D,
                             0,
                             supported ? bc3 : GL_RGBA8,
                             image.width,
                             image.height,
                             0,
                             GL_RGBA,
                             GL_UNSIGNED_BYTE,
                             nullptr);
                if (glGetError() != GL_NO_ERROR) {
                    throw std::runtime_error("Texture allocation failed");
                }
                image.blockCompressed = supported;
                {
                    image.partialTexture = entry.texture;
                    image.partialBytes = cost;
                    bytes_ += cost;
                    guard.published = true;
                    budget_.report({0, bytes_});
                    ++uploads_;
                    waiting_ = true;
                    return resident(); // allocation-only attempt; operations=1 progresses
                }
            }
            {
                ++uploads_;
                const bool complete = image.blockCompressed
                                          ? copyBlockTextureRegion(image.upload,
                                                                   entry.texture,
                                                                   image.pixels.get(),
                                                                   image.width,
                                                                   image.height,
                                                                   blockRegion)
                                          : copyTextureRegion(image.upload,
                                                              entry.texture,
                                                              image.pixels.get(),
                                                              image.width,
                                                              image.height,
                                                              region);
                if (!complete) {
                    waiting_ = true;
                    return resident();
                }
                bytes_ -= image.partialBytes;
                image.partialTexture = 0;
                image.partialBytes = 0;
                guard.published = false; // entry now owns the completed texture
            }
            image.pixels.reset(); // upload consumes the CPU copy, before mip generation
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
            // Query each mip: compressed GPU storage is not RGBA byte count.
            entry.bytes = 0;
            for (int level = 0, w = image.width, h = image.height;;
                 ++level, w = std::max(1, w / 2), h = std::max(1, h / 2)) {
                GLint compressed = GL_FALSE, bytes = 0;
                glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_COMPRESSED, &compressed);
                if (compressed) {
                    glGetTexLevelParameteriv(
                        GL_TEXTURE_2D, level, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &bytes);
                }
                entry.bytes +=
                    compressed && bytes > 0 ? std::size_t(bytes) : std::size_t(w) * h * 4;
                if (w == 1 && h == 1) {
                    break;
                }
            }
            if (glGetError() != GL_NO_ERROR) {
                throw std::runtime_error("Texture mip generation/storage query failed");
            }
            entry.ownership =
                ownership_->cache.adopt({++ownership_->serial, LowMemory::ResourceKind::Texture},
                                        {entry.texture, 0, entry.bytes});
            if (!entry.ownership) {
                throw std::runtime_error("Texture ownership pool exhausted");
            }
            if (found != entries_.end()) {
                auto retired = found->second;
                found->second = entry; // no map-node allocation during refinement
                releaseGpu(retired);
                bytes_ -= retired.bytes;
            } else {
                entries_.emplace(cacheKey, entry);
            }
            guard.published = true;
            bytes_ += entry.bytes;
            budget_.report({0, bytes_});
            Diagnostics::record("texture.ready", [&] {
                return path + " size=" + std::to_string(image.width) + "x" +
                       std::to_string(image.height) + " gpu_bytes=" + std::to_string(entry.bytes) +
                       " bc3_requested=" + std::to_string(image.blockCompressed);
            });
            failures_.erase(cacheKey);
            pending_.erase(cacheKey);
            return entry.texture;
        }
        if (found != entries_.end() &&
            (found->second.mip < 0 || found->second.mip <= (fullResolution ? 0 : quality_)) &&
            now - found->second.checked < std::chrono::seconds(1)) {
            return resident();
        }
        if (pending_.size() >= 2 || stagingRetryFrame_ == frame_) {
            waiting_ = true;
            return resident();
        }
        const bool hasOld = found != entries_.end();
        const auto stamp = hasOld ? found->second.stamp : std::filesystem::file_time_type{};
        const auto oldSize = hasOld ? found->second.size : 0;
        const int mipReduction = fullResolution ? 0 : quality_;
        const auto oldMip = hasOld ? found->second.mip : -1;
        auto decode = [assets, path, hasOld, stamp, oldSize, mipReduction, oldMip, fullResolution] {
            if (!materialTexturePath(path)) {
                throw std::runtime_error("Unsupported material texture");
            }
            const auto file = assets.resolve(path);
            Decoded result;
            result.stamp = std::filesystem::last_write_time(assetContainerPath(file));
            result.size = std::filesystem::file_size(assetContainerPath(file));
            if (hasOld && result.stamp == stamp && result.size == oldSize &&
                (oldMip < 0 || oldMip <= mipReduction)) {
                result.unchanged = true;
                return result;
            }
            if (!result.size || (!embeddedAsset(path) && !compressedTextureAsset(file) &&
                                 result.size > 32 * 1024 * 1024)) {
                throw std::runtime_error("Material texture exceeds 32 MiB or is empty");
            }
            if (embeddedAsset(path)) {
                const auto reference = assetContainerPath(path).generic_string();
                const auto root = readModelContainer(assetContainerPath(file), reference);
                const auto& image = root->at("embeddedAssets").at(embeddedAssetName(path));
                if (root->value("streamedModel", false) && image.contains("mips")) {
                    const auto& mips = image.at("mips");
                    if (!mips.is_array() || mips.empty() || mips.size() > 12) {
                        throw std::runtime_error("Invalid texture mip manifest");
                    }
                    const int desired =
                        !hasOld && !fullResolution ? std::max(3, mipReduction) : mipReduction;
                    const Json* chosen = nullptr;
                    int previous = 0;
                    for (const auto& mip : mips) {
                        const auto level = mip.at("level").get<int>();
                        if (level != previous + 1) {
                            throw std::runtime_error("Invalid mip sequence");
                        }
                        previous = level;
                        if (level <= desired) {
                            chosen = &mip;
                        }
                    }
                    result.mip = chosen ? chosen->at("level").get<int>() : 0;
                    if (chosen) {
                        const auto member = chosen->at("member").get<std::string>();
                        if (!embeddedAsset(member) ||
                            assetContainerPath(member) != assetContainerPath(path)) {
                            throw std::runtime_error("Invalid texture mip reference");
                        }
                        const auto mip = readModelMember(assetContainerPath(file),
                                                         reference,
                                                         embeddedAssetName(member),
                                                         32 * 1024 * 1024);
                        result.width = mip->at("width").get<int>();
                        result.height = mip->at("height").get<int>();
                        if (mip->value("format", "") != "LegacyEngineTextureMip" ||
                            mip->at("version") != 1 ||
                            mip->value("encoding", "") != "rgba8-bottom-up" ||
                            mip->at("level").get<int>() != result.mip || result.width < 1 ||
                            result.height < 1 || result.width > 2048 || result.height > 2048 ||
                            chosen->at("width").get<int>() != result.width ||
                            chosen->at("height").get<int>() != result.height ||
                            !mip->at("bytes").is_binary() ||
                            mip->at("bytes").get_binary().size() !=
                                std::size_t(result.width) * result.height * 4) {
                            throw std::runtime_error("Invalid cooked texture mip");
                        }
                        const auto& bytes = mip->at("bytes").get_binary();
                        result.staging.reserve(bytes.size());
                        result.pixels.reset(static_cast<unsigned char*>(std::malloc(bytes.size())));
                        if (!result.pixels) {
                            throw std::bad_alloc();
                        }
                        std::memcpy(result.pixels.get(), bytes.data(), bytes.size());
                        if (std::filesystem::last_write_time(assetContainerPath(file)) !=
                                result.stamp ||
                            std::filesystem::file_size(assetContainerPath(file)) != result.size) {
                            throw std::runtime_error("Texture changed while streaming; retrying");
                        }
                        return result;
                    }
                }
            }
            LowMemory::StagingReservation encodedStaging;
            encodedStaging.reserve(embeddedAsset(path) ? 32u * 1024 * 1024
                                   : compressedTextureAsset(file)
                                       ? compressedImageBytes(file, 32u * 1024 * 1024)
                                       : std::size_t(result.size));
            auto encoded = readAssetBytes(file, 32 * 1024 * 1024);
            int channels = 0;
            if (!stbi_info_from_memory(encoded.data(),
                                       int(encoded.size()),
                                       &result.width,
                                       &result.height,
                                       &channels) ||
                result.width <= 0 || result.height <= 0 || result.width > 4096 ||
                result.height > 4096) {
                throw std::runtime_error("Material texture requires at most 4096 x 4096 pixels");
            }
            const auto rgbaBytes = std::size_t(result.width) * result.height * 4;
            // Full decode plus first reduced image is the largest filter overlap.
            const auto reducedBytes = mipReduction > 0 && (result.width > 1 || result.height > 1)
                                          ? std::size_t(std::max(1, result.width / 2)) *
                                                std::max(1, result.height / 2) * 4
                                          : 0;
            result.staging.reserve(rgbaBytes + reducedBytes, encodedStaging.bytes());
            std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
                stbi_load_from_memory(encoded.data(),
                                      int(encoded.size()),
                                      &result.width,
                                      &result.height,
                                      &channels,
                                      4),
                stbi_image_free);
            if (!pixels) {
                throw std::runtime_error("Cannot decode material texture");
            }
            const auto row = std::size_t(result.width) * 4;
            for (int y = 0; y < result.height / 2; ++y) {
                std::swap_ranges(pixels.get() + y * row,
                                 pixels.get() + (y + 1) * row,
                                 pixels.get() + (result.height - y - 1) * row);
            }
            result.pixels = std::move(pixels); // no full-resolution RGBA duplicate
            decltype(encoded){}.swap(encoded); // no longer needed during filtering
            encodedStaging.reset();
            // Box-filter on the worker, reducing both upload cost and residency.
            for (int mip = 0; mip < mipReduction && (result.width > 1 || result.height > 1);
                 ++mip) {
                const int w = std::max(1, result.width / 2), h = std::max(1, result.height / 2);
                Decoded::Pixels reduced(
                    static_cast<unsigned char*>(std::malloc(std::size_t(w) * h * 4)), std::free);
                if (!reduced) {
                    throw std::bad_alloc();
                }
                for (int y = 0; y < h; ++y) {
                    for (int x = 0; x < w; ++x) {
                        for (int c = 0; c < 4; ++c) {
                            unsigned sum = 0, samples = 0;
                            // Include odd trailing rows/columns in the final destination texel.
                            const int endX = (x + 1) * result.width / w,
                                      endY = (y + 1) * result.height / h;
                            for (int sy = y * result.height / h; sy < endY; ++sy) {
                                for (int sx = x * result.width / w; sx < endX; ++sx) {
                                    sum +=
                                        result.pixels
                                            .get()[(std::size_t(sy) * result.width + sx) * 4 + c];
                                    ++samples;
                                }
                            }
                            reduced.get()[(std::size_t(y) * w + x) * 4 + c] =
                                static_cast<unsigned char>((sum + samples / 2) / samples);
                        }
                    }
                }
                result.pixels = std::move(reduced);
                result.width = w;
                result.height = h;
            }
            if (std::filesystem::last_write_time(assetContainerPath(file)) != result.stamp ||
                std::filesystem::file_size(assetContainerPath(file)) != result.size) {
                throw std::runtime_error("Texture changed while streaming; retrying");
            }
            return result;
        };
        auto request = WorkerPool::shared().submit(decode);
        waiting_ = true;
        if (request) {
            pending_.emplace(cacheKey, std::move(*request));
        }
        return resident();
    } catch (const ResourceBudget::Deferred&) {
        waiting_ = true;
        // Publication deferral keeps the payload. A worker admission exception
        // consumes its future without a result: remove it so a new job can retry.
        const auto pending = pending_.find(cacheKey);
        if (pending != pending_.end() && pending->second.consumedWithoutResult()) {
            pending_.erase(pending);
            stagingRetryFrame_ = frame_; // no worker requeue churn within this cache frame
        }
        return resident();
    } catch (const std::exception& e) {
        const auto failed = pending_.find(cacheKey);
        if (failed != pending_.end()) {
            cancelPendingGpu(failed->second);
        }
        pending_.erase(cacheKey); // failed futures/results must not be polled again
        // A failed refinement must not discard an unchanged, valid coarse
        // image. A changed/deleted source still follows normal stale removal.
        found = entries_.find(cacheKey);
        bool keepCoarse = false;
        if (found != entries_.end() && found->second.mip > (fullResolution ? 0 : quality_)) {
            try {
                const auto source = assetContainerPath(assets.resolve(path));
                keepCoarse = std::filesystem::last_write_time(source) == found->second.stamp &&
                             std::filesystem::file_size(source) == found->second.size;
            } catch (const std::exception&) { /* Missing/changed source invalidates fallback. */
            }
        }
        if (found != entries_.end() && !keepCoarse) {
            if (found->second.texture) {
                releaseGpu(found->second);
            }
            bytes_ -= found->second.bytes;
            entries_.erase(found);
        }
        budget_.report({0, bytes_});
        error = path + ": " + e.what();
        if (failures_.size() > 256) {
            failures_.clear();
        }
        failures_[cacheKey] = {now, error};
        return keepCoarse ? found->second.texture : 0;
    }
}

void MaterialTextureCache::invalidate(const std::vector<std::string>& paths) {
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (AssetChanges::matches(it->first, paths)) {
            cancelPendingGpu(it->second);
            it = pending_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (AssetChanges::matches(it->first, paths)) {
            bytes_ -= it->second.bytes;
            releaseGpu(it->second);
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = failures_.begin(); it != failures_.end();) {
        if (AssetChanges::matches(it->first, paths)) {
            it = failures_.erase(it);
        } else {
            ++it;
        }
    }
    budget_.report({0, bytes_});
}
