#pragma once
#include "models/model_asset.hpp"
// Engine source-format allowlist; internal Assimp dependencies are not advertised.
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

DocumentArray<Json> generateTextureMips(const DocumentBytes& encoded);
