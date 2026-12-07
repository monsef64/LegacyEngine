#pragma once
#include "models/model_asset.hpp"
// Source-format allowlist shared by the editor, runtime and export pipeline.
std::string modelImportExtensions();
bool importableModel(const std::filesystem::path& path);
std::string importModel(AssetManager& assets,
                        const std::filesystem::path& source,
                        const std::string& folder = {},
                        bool publishRevision = true);

// Headless/offline conversion. Produces a self-contained compact container;
// does not modify the source or overwrite an existing destination.
void convertModelAsset(const std::filesystem::path& source,
                       const std::filesystem::path& destination);

// Returns no levels on an image decode failure, preserving the original texture.
// Optional diagnostic explains the skip; later allocation/packing errors still propagate.
DocumentArray<Json> generateTextureMips(const DocumentBytes& encoded,
                                        std::string* diagnostic = nullptr);
