#pragma once
#include "assets/assets.hpp"
#include "project/json_io.hpp"
#include <array>

namespace GameExport {
struct Settings {
    std::string name, company, version, description, copyright, icon, output, player;
    std::string startLevel;
    unsigned chunkMiB = 1;
    bool debugMode = false;
};
void validate(const Settings& settings);
// Builds in a private sibling directory; existing output is never overwritten.
void build(const Settings& settings,
           const AssetManager& assets,
           const std::string& scene,
           const std::filesystem::path& engineData);
struct Mounted {
    std::filesystem::path root;
    Json metadata;
    std::shared_ptr<const RuntimeFiles> files;
    Mounted() = default;
    Mounted(const Mounted&) = delete;
    Mounted& operator=(const Mounted&) = delete;
    ~Mounted();
};
// Authenticate the manifest and bootstrap native project/engine files. Assets
// are authenticated/decompressed on demand through files, in bounded chunks.
// Private plaintext files survive outstanding worker copies and are then removed.
void mount(const std::filesystem::path& executable, Mounted& mounted);
} // namespace GameExport
