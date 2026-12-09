#include "editor_qt/texture_document.hpp"
#include "project/json_io.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stb_image.h>
#include <stdexcept>

QtTextureDocument loadQtTextureDocument(const std::filesystem::path& file) {
    // stb's input-length and Qt's dimensions are signed integers. Retain that
    // codec constraint, rather than introducing a viewer allocation budget.
    auto encoded = readAssetBytes(file, std::size_t(std::numeric_limits<int>::max()));
    if (encoded.empty() || encoded.size() > std::size_t(std::numeric_limits<int>::max())) {
        throw std::runtime_error("Texture input exceeds decoder length range");
    }
    const auto length = int(encoded.size());
    QtTextureDocument result;
    int channels = 0;
    if (!stbi_info_from_memory(encoded.data(), length, &result.width, &result.height, &channels) ||
        result.width <= 0 || result.height <= 0) {
        throw std::runtime_error("Invalid or unsupported texture header");
    }
    const auto width = std::size_t(result.width), height = std::size_t(result.height);
    if (width > std::numeric_limits<std::size_t>::max() / height / 4 ||
        result.width > std::numeric_limits<int>::max() / 4) {
        throw std::runtime_error("Texture dimensions overflow the viewer's image layout");
    }
    const auto count = width * height * 4;
    if (stbi_is_hdr_from_memory(encoded.data(), length)) {
        std::unique_ptr<float, decltype(&stbi_image_free)> pixels(
            stbi_loadf_from_memory(
                encoded.data(), length, &result.width, &result.height, &channels, 4),
            stbi_image_free);
        if (!pixels) {
            throw std::runtime_error("Cannot decode HDR texture");
        }
        if (count > result.hdr.max_size()) {
            throw std::runtime_error("HDR pixel count exceeds addressable storage");
        }
        result.hdr.assign(pixels.get(), pixels.get() + count);
    } else {
        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(
                encoded.data(), length, &result.width, &result.height, &channels, 4),
            stbi_image_free);
        if (!pixels) {
            throw std::runtime_error("Cannot decode texture");
        }
        const QImage borrowed(
            pixels.get(), result.width, result.height, result.width * 4, QImage::Format_RGBA8888);
        result.image = borrowed.copy();
        if (result.image.isNull()) {
            throw std::runtime_error("Cannot allocate texture display image");
        }
    }
    return result;
}

QImage QtTextureDocument::display(double exposure, double gamma) const {
    if (!highDynamicRange()) {
        return image;
    }
    if (!std::isfinite(exposure) || !std::isfinite(gamma) || gamma <= 0) {
        throw std::runtime_error("Invalid HDR display parameters");
    }
    QImage output(width, height, QImage::Format_RGBA8888);
    if (output.isNull()) {
        throw std::runtime_error("Cannot allocate HDR display image");
    }
    const double gain = std::exp2(exposure);
    if (!std::isfinite(gain)) {
        throw std::runtime_error("HDR exposure exceeds display range");
    }
    for (int y = 0; y < height; ++y) {
        auto* row = output.scanLine(y);
        for (int x = 0; x < width; ++x) {
            const auto offset = (std::size_t(y) * width + x) * 4;
            for (int channel = 0; channel < 3; ++channel) {
                const double source = hdr[offset + channel];
                const double linear = std::isfinite(source) ? std::max(0., source) * gain : 0.;
                const double mapped = std::isinf(linear) ? 1 : linear / (1 + linear);
                row[x * 4 + channel] = static_cast<unsigned char>(
                    std::clamp(std::pow(mapped, 1 / gamma), 0., 1.) * 255 + .5);
            }
            row[x * 4 + 3] = 255;
        }
    }
    return output;
}
