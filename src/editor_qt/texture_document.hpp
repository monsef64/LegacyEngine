#pragma once
#include <QImage>
#include <filesystem>
#include <vector>

// Explicit full-size CPU viewer document; no thumbnail cache or GPU upload.
struct QtTextureDocument {
    QImage image;
    std::vector<float> hdr;
    int width = 0, height = 0;
    bool highDynamicRange() const {
        return !hdr.empty();
    }
    QImage display(double exposure, double gamma) const;
};
QtTextureDocument loadQtTextureDocument(const std::filesystem::path& file);
