#pragma once
#include "assets/assets.hpp"
#include "project/json_io.hpp"
#include <algorithm>

// Project registry; object assignments are stored by name, never by unstable index.
struct TagSettings {
    inline static std::vector<std::string> names{"Untagged"};
    std::filesystem::path root;
    bool visible = false;
    std::string error;
    static bool valid(const std::string& name) {
        return !name.empty() && name.size() <= 64 &&
               std::none_of(
                   name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; });
    }
    static bool contains(const std::string& name) {
        return std::find(names.begin(), names.end(), name) != names.end();
    }
    static std::filesystem::path file(const AssetManager& assets) {
        return (assets.root.filename() == "Assets" ? assets.root.parent_path() : assets.root) /
               "Settings/Tags.json";
    }
    static std::string get(const World& world, Entity entity) {
        const auto* tag = world.tryGet<ObjectTag>(entity);
        return tag ? tag->value : "Untagged";
    }
    void load(const AssetManager& assets) {
        if (root == assets.root) {
            return;
        }
        root = assets.root;
        names = {"Untagged"};
        error.clear();
        try {
            if (!std::filesystem::exists(file(assets))) {
                return;
            }
            auto data = readJsonFile(file(assets), 32768);
            if (data.at("version") != 1) {
                throw std::runtime_error("Invalid tags version");
            }
            const auto loaded = data.at("tags").get<std::vector<std::string>>();
            if (loaded.size() > 128) {
                throw std::runtime_error("Maximum 128 tags");
            }
            auto staged = names;
            for (const auto& name : loaded) {
                if (!valid(name) || std::find(staged.begin(), staged.end(), name) != staged.end()) {
                    throw std::runtime_error("Invalid or duplicate tag");
                }
                staged.push_back(name);
            }
            names = std::move(staged);
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    void save(const AssetManager& assets) {
        try {
            writeJsonFile(file(assets),
                          Json{{"version", 1},
                               {"tags", std::vector<std::string>(names.begin() + 1, names.end())}});
            error.clear();
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
};
