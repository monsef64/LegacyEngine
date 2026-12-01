#pragma once
#include "assets/assets.hpp"
#include "project/json_io.hpp"
struct DiscordSettings {
    bool enabled = false, visible = false;
    std::filesystem::path root;
    std::string error;
    static std::filesystem::path file(const AssetManager& assets) {
        return (assets.root.filename() == "Assets" ? assets.root.parent_path() : assets.root) /
               "Settings/DiscordRPC.json";
    }
    void load(const AssetManager& assets) {
        if (root == assets.root) {
            return;
        }
        root = assets.root;
        enabled = false;
        error.clear();
        try {
            if (std::filesystem::exists(file(assets))) {
                const auto data = readJsonFile(file(assets), 4096);
                if (data.at("version") != 1 || !data.at("enabled").is_boolean()) {
                    throw std::runtime_error("Invalid Discord RPC settings");
                }
                enabled = data.at("enabled").get<bool>();
            }
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    void save(const AssetManager& assets) const {
        writeJsonFile(file(assets), Json{{"version", 1}, {"enabled", enabled}});
    }
};
