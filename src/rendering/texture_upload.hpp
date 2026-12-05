#pragma once
#include "core/upload_progress.hpp"
#include <glad/gl.h>
// RGBA8 row/tile transfer plan. A narrow byte budget may split a row, but
// never a pixel. Full rows are grouped to avoid one-frame-per-row latency.
struct TextureCopyRegion {
    GLint x = 0, y = 0;
    GLsizei width = 0, height = 0;
    std::size_t bytes = 0;
};
inline TextureCopyRegion textureCopyRegion(const UploadProgress& progress,
                                           int width,
                                           int height,
                                           Streaming::Budget& budget = Streaming::shared(),
                                           std::size_t pixelBytes = 4) {
    if (!pixelBytes || width <= 0 || height <= 0 ||
        std::size_t(width) > SIZE_MAX / pixelBytes / std::size_t(height)) {
        throw std::length_error("Invalid texture upload dimensions");
    }
    const auto row = std::size_t(width) * pixelBytes, total = row * std::size_t(height);
    const auto offset = progress.copied();
    if (offset > total || offset % pixelBytes) {
        throw std::logic_error("Invalid RGBA upload progress");
    }
    if (offset == total) {
        return {};
    }
    if (budget.limits.bytes && budget.limits.bytes < pixelBytes) {
        throw std::length_error("Texture streaming budget cannot fit one RGBA pixel");
    }
    const auto allowance = progress.next(total, total, budget);
    const auto x = (offset % row) / pixelBytes, y = offset / row;
    TextureCopyRegion region;
    region.x = GLint(x);
    region.y = GLint(y);
    if (!x && allowance >= row) {
        region.width = width;
        region.height = GLsizei(allowance / row);
        region.bytes = row * std::size_t(region.height);
    } else {
        region.width = GLsizei(std::min(allowance / pixelBytes, std::size_t(width) - x));
        region.height = 1;
        region.bytes = std::size_t(region.width) * pixelBytes;
    }
    if (!region.bytes) {
        throw ResourceBudget::Deferred{};
    }
    return region;
}
inline bool copyTextureRegion(UploadProgress& progress,
                              GLuint texture,
                              const unsigned char* pixels,
                              int width,
                              int height,
                              const TextureCopyRegion& region,
                              GLenum bindingTarget = GL_TEXTURE_2D,
                              GLenum imageTarget = GL_TEXTURE_2D,
                              GLenum format = GL_RGBA,
                              GLenum type = GL_UNSIGNED_BYTE,
                              std::size_t pixelBytes = 4) {
    if (!texture || !pixels || (pixelBytes != 4 && pixelBytes != 12) || width <= 0 || height <= 0 ||
        region.width <= 0 || region.height <= 0 || region.x < 0 || region.y < 0 ||
        region.width > width - region.x || region.height > height - region.y ||
        (region.height > 1 && (region.x != 0 || region.width != width)) ||
        region.bytes != std::size_t(region.width) * std::size_t(region.height) * pixelBytes ||
        region.bytes > 1024 * 1024 ||
        progress.copied() !=
            (std::size_t(region.y) * std::size_t(width) + std::size_t(region.x)) * pixelBytes) {
        throw std::logic_error("Invalid texture copy input/region");
    }
    glBindTexture(bindingTarget, texture);
    glTexSubImage2D(imageTarget,
                    0,
                    region.x,
                    region.y,
                    region.width,
                    region.height,
                    format,
                    type,
                    pixels + progress.copied());
    if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Texture tile upload failed");
    }
    progress.commit(region.bytes);
    return progress.copied() == std::size_t(width) * std::size_t(height) * pixelBytes;
}

// Driver-compressed BC uploads use RGBA source tiles aligned to 4x4 blocks.
// Progress is in padded RGBA block bytes (64), conservatively charging edge
// blocks too. This permits bounded horizontal splits with source row stride.
struct BlockTextureCopyRegion {
    TextureCopyRegion pixels;
    std::size_t chargeBytes = 0;
};
inline BlockTextureCopyRegion
blockTextureCopyRegion(const UploadProgress& progress,
                       int width,
                       int height,
                       Streaming::Budget& budget = Streaming::shared()) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) {
        throw std::length_error("Invalid block texture dimensions");
    }
    const auto columns = (std::size_t(width) + 3) / 4;
    const auto rows = (std::size_t(height) + 3) / 4;
    const auto total = columns * rows * 64;
    if (progress.copied() % 64 || progress.copied() > total) {
        throw std::logic_error("Invalid block texture progress");
    }
    if (progress.copied() == total) {
        return {};
    }
    if (budget.limits.bytes && budget.limits.bytes < 64) {
        throw std::length_error("Texture streaming budget cannot fit one RGBA BC block");
    }
    const auto allowance = progress.next(total, total, budget) / 64;
    if (!allowance) {
        throw ResourceBudget::Deferred{};
    }
    const auto first = progress.copied() / 64;
    const auto x = first % columns, y = first / columns;
    const auto blockColumns = std::min(columns - x, allowance);
    const auto blockRows =
        x == 0 && blockColumns == columns ? std::min(rows - y, allowance / columns) : 1;
    BlockTextureCopyRegion out;
    out.chargeBytes = blockColumns * blockRows * 64;
    out.pixels.x = GLint(x * 4);
    out.pixels.y = GLint(y * 4);
    out.pixels.width = GLsizei(std::min(blockColumns * 4, std::size_t(width) - x * 4));
    out.pixels.height = GLsizei(std::min(blockRows * 4, std::size_t(height) - y * 4));
    out.pixels.bytes = std::size_t(out.pixels.width) * out.pixels.height * 4;
    return out;
}
inline bool copyBlockTextureRegion(UploadProgress& progress,
                                   GLuint texture,
                                   const unsigned char* pixels,
                                   int width,
                                   int height,
                                   const BlockTextureCopyRegion& region) {
    const auto& r = region.pixels;
    if (!texture || !pixels || width <= 0 || height <= 0 || r.x < 0 || r.y < 0 || r.x % 4 ||
        r.y % 4 || r.width <= 0 || r.height <= 0 || r.width > width - r.x ||
        r.height > height - r.y || (r.width % 4 && r.x + r.width != width) ||
        (r.height % 4 && r.y + r.height != height) || (r.height > 4 && (r.x || r.width != width)) ||
        r.bytes != std::size_t(r.width) * r.height * 4 ||
        region.chargeBytes !=
            ((std::size_t(r.width) + 3) / 4) * ((std::size_t(r.height) + 3) / 4) * 64 ||
        region.chargeBytes > 1024 * 1024 ||
        progress.copied() !=
            ((std::size_t(r.y) / 4) * ((std::size_t(width) + 3) / 4) + std::size_t(r.x) / 4) * 64) {
        throw std::logic_error("Invalid block texture copy region");
    }
    // Native GL unpack state belongs to the caller; restore it even on GL error.
    constexpr GLenum names[]{
        GL_UNPACK_ROW_LENGTH, GL_UNPACK_ALIGNMENT, GL_UNPACK_SKIP_PIXELS, GL_UNPACK_SKIP_ROWS};
    GLint previous[4]{};
    for (unsigned i = 0; i < 4; ++i) {
        glGetIntegerv(names[i], &previous[i]);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, width);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexSubImage2D(GL_TEXTURE_2D,
                    0,
                    r.x,
                    r.y,
                    r.width,
                    r.height,
                    GL_RGBA,
                    GL_UNSIGNED_BYTE,
                    pixels + (std::size_t(r.y) * width + r.x) * 4);
    for (unsigned i = 0; i < 4; ++i) {
        glPixelStorei(names[i], previous[i]);
    }
    if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("BC texture tile upload failed");
    }
    progress.commit(region.chargeBytes);
    return progress.copied() ==
           ((std::size_t(width) + 3) / 4) * ((std::size_t(height) + 3) / 4) * 64;
}
