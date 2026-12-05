// Production RGBA tile helper through CPU-backed stub GL; no real GPU/context.
#include "rendering/texture_upload.hpp"
#include <array>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>
static int width = 0, height = 0;
static GLuint bound = 0;
static std::size_t pixelBytes = 4;
static GLenum expectedBinding = GL_TEXTURE_2D, expectedImage = GL_TEXTURE_2D;
static GLenum expectedFormat = GL_RGBA, expectedType = GL_UNSIGNED_BYTE;
static bool fail = false;
static GLenum error = GL_NO_ERROR;
static std::array<GLint, 4> unpack{0, 4, 0, 0};
static unsigned unpackIndex(GLenum name) {
    switch (name) {
    case GL_UNPACK_ROW_LENGTH:
        return 0;
    case GL_UNPACK_ALIGNMENT:
        return 1;
    case GL_UNPACK_SKIP_PIXELS:
        return 2;
    case GL_UNPACK_SKIP_ROWS:
        return 3;
    default:
        assert(false);
        return 0;
    }
}
static void GLAD_API_PTR getInteger(GLenum name, GLint* value) {
    *value = unpack[unpackIndex(name)];
}
static void GLAD_API_PTR pixelStore(GLenum name, GLint value) {
    unpack[unpackIndex(name)] = value;
}
static std::vector<unsigned char> output;
static void GLAD_API_PTR bind(GLenum target, GLuint texture) {
    assert(target == expectedBinding);
    bound = texture;
}
static void GLAD_API_PTR subimage(GLenum target,
                                  GLint level,
                                  GLint x,
                                  GLint y,
                                  GLsizei w,
                                  GLsizei h,
                                  GLenum format,
                                  GLenum type,
                                  const void* data) {
    assert(target == expectedImage && level == 0 && bound == 1 && format == expectedFormat &&
           type == expectedType);
    assert(x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= width && y + h <= height);
    if (fail) {
        fail = false;
        error = GL_OUT_OF_MEMORY;
        return;
    }
    auto* input = static_cast<const unsigned char*>(data);
    for (int row = 0; row < h; ++row) {
        std::memcpy(output.data() + (std::size_t(y + row) * width + x) * pixelBytes,
                    input + std::size_t(row) * (unpack[0] ? unpack[0] : w) * pixelBytes,
                    std::size_t(w) * pixelBytes);
    }
}
static GLenum GLAD_API_PTR getError() {
    const auto result = error;
    error = GL_NO_ERROR;
    return result;
}
int main() {
    glad_glBindTexture = bind;
    glad_glTexSubImage2D = subimage;
    glad_glGetError = getError;
    glad_glGetIntegerv = getInteger;
    glad_glPixelStorei = pixelStore;
    struct Case {
        std::size_t allowance, pixel;
        bool cube;
    };
    for (const auto test : {Case{20, 4, false}, Case{128 * 1024, 4, true}, Case{300, 12, false}}) {
        const auto allowance = test.allowance;
        pixelBytes = test.pixel;
        expectedBinding = test.cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
        expectedImage = test.cube ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + 3 : GL_TEXTURE_2D;
        expectedFormat = pixelBytes == 12 ? GL_RGB : GL_RGBA;
        expectedType = pixelBytes == 12 ? GL_FLOAT : GL_UNSIGNED_BYTE;
        width = 257;
        height = 33;
        std::vector<unsigned char> pixels(std::size_t(width) * height * pixelBytes);
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            pixels[i] = static_cast<unsigned char>(i * 7 + 13);
        }
        output.assign(pixels.size(), 0);
        Streaming::Budget budget;
        budget.limits.bytes = allowance;
        budget.limits.operations = 1;
        budget.limits.time = std::chrono::hours(1);
        UploadProgress progress;
        bool complete = false, injected = false;
        unsigned frames = 0;
        while (!complete) {
            assert(++frames < 2000);
            budget.beginFrame();
            const auto region = textureCopyRegion(progress, width, height, budget, pixelBytes);
            assert(region.bytes && region.bytes % pixelBytes == 0 && region.bytes <= allowance);
            Streaming::Work work(region.bytes, budget);
            if (!injected) {
                fail = true;
                injected = true;
                bool rejected = false;
                try {
                    copyTextureRegion(progress,
                                      1,
                                      pixels.data(),
                                      width,
                                      height,
                                      region,
                                      expectedBinding,
                                      expectedImage,
                                      expectedFormat,
                                      expectedType,
                                      pixelBytes);
                } catch (const std::runtime_error&) {
                    rejected = true;
                }
                assert(rejected && progress.copied() == 0);
                continue;
            }
            complete = copyTextureRegion(progress,
                                         1,
                                         pixels.data(),
                                         width,
                                         height,
                                         region,
                                         expectedBinding,
                                         expectedImage,
                                         expectedFormat,
                                         expectedType,
                                         pixelBytes);
            assert(budget.stats().oversizedBytes == 0);
        }
        assert(output == pixels);
        assert(textureCopyRegion(progress, width, height, budget, pixelBytes).bytes == 0);
    }
    pixelBytes = 4;
    expectedBinding = expectedImage = GL_TEXTURE_2D;
    expectedFormat = GL_RGBA;
    expectedType = GL_UNSIGNED_BYTE;
    for (const auto allowance : {std::size_t(64), std::size_t(130), std::size_t(128 * 1024)}) {
        width = 257;
        height = 33;
        std::vector<unsigned char> pixels(std::size_t(width) * height * 4);
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            pixels[i] = (i * 19 + 7) % 251;
        }
        output.assign(pixels.size(), 0);
        Streaming::Budget budget;
        budget.limits.bytes = allowance;
        budget.limits.operations = 1;
        budget.limits.time = std::chrono::hours(1);
        UploadProgress progress;
        bool complete = false, injected = false;
        unsigned attempts = 0;
        while (!complete) {
            assert(++attempts < 2000);
            budget.beginFrame();
            const auto region = blockTextureCopyRegion(progress, width, height, budget);
            assert(region.chargeBytes && region.chargeBytes <= allowance);
            Streaming::Work work(region.chargeBytes, budget);
            const std::array<GLint, 4> original{17, 8, 2, 3};
            unpack = original;
            if (!injected) {
                injected = fail = true;
                bool rejected = false;
                try {
                    copyBlockTextureRegion(progress, 1, pixels.data(), width, height, region);
                } catch (const std::runtime_error&) {
                    rejected = true;
                }
                assert(rejected && progress.copied() == 0 && unpack == original);
                continue;
            }
            complete = copyBlockTextureRegion(progress, 1, pixels.data(), width, height, region);
            assert(unpack == original && budget.stats().oversizedBytes == 0);
        }
        assert(output == pixels);
        assert(blockTextureCopyRegion(progress, width, height, budget).chargeBytes == 0);
    }
    unpack = {0, 4, 0, 0};
    Streaming::Budget tiny;
    tiny.limits.bytes = 3;
    UploadProgress fresh;
    bool rejected = false;
    try {
        textureCopyRegion(fresh, 1, 1, tiny);
    } catch (const std::length_error&) {
        rejected = true;
    }
    assert(rejected);
    tiny.limits.bytes = 63;
    rejected = false;
    try {
        blockTextureCopyRegion(fresh, 257, 33, tiny);
    } catch (const std::length_error&) {
        rejected = true;
    }
    assert(rejected);
    std::cout
        << "TEXTURE_UPLOAD_OK actual tile helper; split rows/grouped rows; exact odd-width RGBA/cubemap-face/RGB-float contents; single-op frames; BC-aligned horizontal/grouped tiles and unpack-state restoration; failed-copy noncommit; subpixel budget rejection (stub GL)\n";
}
