#include "assets/image_import.hpp"
#include "memory/staging_reservation.hpp"
#include "project/json_io.hpp"
#include <stb_image.h>

// Editor worker only. Keep original image files unchanged; publish an engine
// asset atomically only after the full lossless compressed stream is written.
namespace {
std::string importImage(const AssetManager& assets,
                        const std::filesystem::path& source,
                        const std::string& parent,
                        bool hdr) {
    if (std::filesystem::is_symlink(source) || !std::filesystem::is_regular_file(source)) {
        throw std::runtime_error("Image import requires a regular, non-symlink file");
    }
    const auto size = std::filesystem::file_size(source);
    const std::size_t limit = (hdr ? 64u : 32u) * 1024 * 1024;
    if (!size || size > limit) {
        throw std::runtime_error("Encoded image exceeds import byte limit");
    }
    LowMemory::StagingReservation staging;
    staging.reserve(std::size_t(size));
    auto bytes = readAssetBytes(source, limit);
    int width = 0, height = 0, channels = 0;
    if ((bool(stbi_is_hdr_from_memory(bytes.data(), int(bytes.size()))) != hdr) ||
        !stbi_info_from_memory(bytes.data(), int(bytes.size()), &width, &height, &channels) ||
        width <= 0 || height <= 0 || width > 4096 || height > (hdr ? 2048 : 4096)) {
        throw std::runtime_error(hdr ? "HDR panorama must be Radiance .hdr, at most 4096 x 2048"
                                     : "Texture must be a supported image, at most 4096 x 4096");
    }
    const std::string extension = hdr ? ".lehdr" : ".letex";
    auto relative =
        (std::filesystem::path(parent) / (source.stem().string() + extension)).generic_string();
    for (unsigned suffix = 2; std::filesystem::exists(assets.resolve(relative)); ++suffix) {
        relative = (std::filesystem::path(parent) /
                    (source.stem().string() + " (" + std::to_string(suffix) + ")" + extension))
                       .generic_string();
    }
    const auto destination = assets.resolve(relative);
    std::filesystem::create_directories(destination.parent_path());
    auto temp = destination;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try {
        std::ofstream out(temp, std::ios::binary);
        if (!out) {
            throw std::runtime_error("Cannot create compressed image asset");
        }
        if (hdr) {
            writeHDRAsset(out, bytes.data(), bytes.size());
        } else {
            writeTextureAsset(out, bytes.data(), bytes.size());
        }
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot finish compressed image asset");
        }
        std::filesystem::rename(temp, destination);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        throw;
    }
    return relative;
}
} // namespace
std::string importHDR(const AssetManager& assets,
                      const std::filesystem::path& source,
                      const std::string& parent) {
    return importImage(assets, source, parent, true);
}
std::string importTexture(const AssetManager& assets,
                          const std::filesystem::path& source,
                          const std::string& parent) {
    return importImage(assets, source, parent, false);
}
