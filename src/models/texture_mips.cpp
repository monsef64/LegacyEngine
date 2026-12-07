#include "memory/tracked_allocator.hpp"
#include "project/json_io.hpp"
#include <algorithm>
#include <cstring>
#include <memory>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_MALLOC(n)                                                                             \
    LowMemory::ownedAllocate(LowMemory::Tag::Staging, (n), alignof(std::max_align_t))
#define STBI_REALLOC(p, n) LowMemory::ownedReallocate((p), (n))
#define STBI_FREE(p) LowMemory::ownedFree(p)
#include <stb_image.h>

// Offline-only decode. Each reduced level becomes a separate independently
// compressed container member. Level zero retains the original encoded image.
DocumentArray<Json> generateTextureMips(const DocumentBytes& encoded) {
    DocumentArray<Json> levels;
    int width = 0, height = 0, channels = 0;
    if (encoded.empty() || encoded.size() > 32 * 1024 * 1024 ||
        !stbi_info_from_memory(encoded.data(), int(encoded.size()), &width, &height, &channels) ||
        width <= 0 || height <= 0 || width > 4096 || height > 4096 || (width == 1 && height == 1)) {
        return levels; // Preserve the original asset's existing runtime decoder path.
    }
    using Pixels = std::unique_ptr<unsigned char, decltype(&LowMemory::ownedFree)>;
    Pixels pixels(
        stbi_load_from_memory(encoded.data(), int(encoded.size()), &width, &height, &channels, 4),
        LowMemory::ownedFree);
    if (!pixels) {
        throw std::runtime_error("Cannot decode imported texture mip source");
    }
    // Match the material loader's bottom-up upload convention.
    const auto row = std::size_t(width) * 4;
    for (int y = 0; y < height / 2; ++y) {
        std::swap_ranges(pixels.get() + y * row,
                         pixels.get() + (y + 1) * row,
                         pixels.get() + (height - 1 - y) * row);
    }
    for (unsigned level = 1; width > 1 || height > 1; ++level) {
        const int w = std::max(1, width / 2), h = std::max(1, height / 2);
        DocumentBytes reduced(std::size_t(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                for (int c = 0; c < 4; ++c) {
                    unsigned sum = 0, samples = 0;
                    for (int sy = y * height / h; sy < (y + 1) * height / h; ++sy) {
                        for (int sx = x * width / w; sx < (x + 1) * width / w; ++sx) {
                            sum += pixels.get()[(std::size_t(sy) * width + sx) * 4 + c];
                            ++samples;
                        }
                    }
                    reduced[(std::size_t(y) * w + x) * 4 + c] =
                        static_cast<unsigned char>((sum + samples / 2) / samples);
                }
            }
        }
        pixels.reset();
        Json mip = {{"format", "LegacyEngineTextureMip"},
                    {"version", 1},
                    {"width", w},
                    {"height", h},
                    {"level", level},
                    {"encoding", "rgba8-bottom-up"}};
        // Keep a staging-owned copy only while producing the next level.
        if (w > 1 || h > 1) {
            pixels.reset(static_cast<unsigned char*>(LowMemory::ownedAllocate(
                LowMemory::Tag::Staging, reduced.size(), alignof(std::max_align_t))));
            if (!pixels) {
                throw std::bad_alloc();
            }
            std::memcpy(pixels.get(), reduced.data(), reduced.size());
        }
        mip["bytes"] = Json::binary(std::move(reduced));
        levels.push_back(std::move(mip));
        width = w;
        height = h;
    }
    return levels;
}
