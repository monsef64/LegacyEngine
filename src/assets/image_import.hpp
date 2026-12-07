#pragma once
#include "assets/assets.hpp"

// Compress individually imported images without changing their source files.
std::string importHDR(const AssetManager& assets,
                      const std::filesystem::path& source,
                      const std::string& parent);

// Preserve encoded texture bytes in a lossless .letex asset.
std::string importTexture(const AssetManager& assets,
                          const std::filesystem::path& source,
                          const std::string& parent);
