#pragma once
#include "animation/pose_throttle.hpp"
#include "assets/assets.hpp"
#include "core/resource_budget.hpp"
#include "lighting/shadow_settings.hpp"
#include "project/json_io.hpp"
#include "rendering/texture_quality.hpp"
#include <SDL3/SDL.h>
struct RenderingSettings {
    bool visible = false, vsync = true;
    ShadowSettings shadows;
    int textureQuality = 0;
    bool textureCompression = false;
    bool animationThrottling = false;
    int cacheCpuMiB = 512, cacheGpuMiB = 512;
    std::string error;
    std::filesystem::path root;
    static std::filesystem::path file(const AssetManager& assets) {
        return (assets.root.filename() == "Assets" ? assets.root.parent_path() : assets.root) /
               "Settings" / "Rendering.json";
    }
    void applyBudget() const {
        PoseThrottling::enabled = animationThrottling;
        ResourceBudget::shared().limit = {std::size_t(cacheCpuMiB) * 1024 * 1024,
                                          std::size_t(cacheGpuMiB) * 1024 * 1024};
    }
    void apply(bool gameplay = false) {
        if (!SDL_GL_SetSwapInterval(gameplay && vsync ? 1 : 0)) {
            error = std::string("Cannot change VSync: ") + SDL_GetError();
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "%s", error.c_str());
        } else {
            error.clear();
            SDL_Log("%s VSync %s",
                    gameplay ? "Game" : "Editor",
                    gameplay && vsync ? "enabled" : "disabled");
        }
    }
    void load(const AssetManager& assets, bool gameplay = false) {
        if (root == assets.root) {
            return;
        }
        root = assets.root;
        vsync = true;
        cacheCpuMiB = cacheGpuMiB = 512;
        animationThrottling = false;
        applyBudget();
        shadows = {};
        textureQuality = 0;
        TextureQuality::project = 0;
        textureCompression = TextureQuality::compression = false;
        error.clear();
        try {
            auto path = file(assets);
            if (std::filesystem::exists(path)) {
                auto json = readJsonFile(path, 4096);
                if ((json.at("version") != 1 && json.at("version") != 2 &&
                     json.at("version") != 3 && json.at("version") != 4 &&
                     json.at("version") != 5 && json.at("version") != 6 &&
                     json.at("version") != 7 && json.at("version") != 8 &&
                     json.at("version") != 9 && json.at("version") != 10 &&
                     json.at("version") != 11) ||
                    !json.at("vsync").is_boolean()) {
                    throw std::runtime_error("Invalid rendering settings");
                }
                if (json.at("version") >= 4) {
                    if (!json.at("textureQuality").is_number_integer()) {
                        throw std::runtime_error("Invalid texture quality");
                    }
                    textureQuality = json.at("textureQuality").get<int>();
                    if (textureQuality < 0 || textureQuality > 3) {
                        throw std::runtime_error("Invalid texture quality");
                    }
                }
                if (json.at("version") >= 11) {
                    if (!json.at("animationThrottling").is_boolean()) {
                        throw std::runtime_error("Invalid animation throttling setting");
                    }
                    animationThrottling = json.at("animationThrottling").get<bool>();
                }
                if (json.at("version") >= 10) {
                    if (!json.at("cacheCpuMiB").is_number_integer() ||
                        !json.at("cacheGpuMiB").is_number_integer()) {
                        throw std::runtime_error("Invalid resource budgets");
                    }
                    cacheCpuMiB = json.at("cacheCpuMiB").get<int>();
                    cacheGpuMiB = json.at("cacheGpuMiB").get<int>();
                    if (cacheCpuMiB < 64 || cacheCpuMiB > 8192 || cacheGpuMiB < 64 ||
                        cacheGpuMiB > 8192) {
                        throw std::runtime_error("Cache budgets must be 64–8192 MiB");
                    }
                }
                if (json.at("version") >= 9) {
                    if (!json.at("textureCompression").is_boolean()) {
                        throw std::runtime_error("Invalid texture compression setting");
                    }
                    textureCompression = json.at("textureCompression").get<bool>();
                }
                TextureQuality::compression = textureCompression;
                TextureQuality::project = textureQuality;
                vsync = json.at("vsync").get<bool>();
                if (json.at("version") >= 2) {
                    if (!json.at("shadowMode").is_number_integer() ||
                        !json.at("shadowResolution").is_number_integer()) {
                        throw std::runtime_error("Invalid shadow settings");
                    }
                    ShadowSettings loaded{json.at("shadowMode").get<int>(),
                                          json.at("shadowResolution").get<int>()};
                    if (!loaded.valid()) {
                        throw std::runtime_error("Invalid shadow mode or resolution");
                    }
                    if (json.at("version") >= 3) {
                        if (!json.at("softShadows").is_boolean()) {
                            throw std::runtime_error("Invalid shadow filtering");
                        }
                        loaded.soft = json.at("softShadows").get<bool>();
                    }
                    shadows = loaded;
                }
            }
        } catch (const std::exception& e) {
            error = e.what();
            return;
        }
        applyBudget();
        apply(gameplay);
    }
    void save(const AssetManager& assets) const {
        writeJsonFile(file(assets),
                      Json{{"version", 11},
                           {"animationThrottling", animationThrottling},
                           {"cacheCpuMiB", cacheCpuMiB},
                           {"cacheGpuMiB", cacheGpuMiB},
                           {"textureCompression", textureCompression},
                           {"textureQuality", textureQuality},
                           {"softShadows", shadows.soft},
                           {"vsync", vsync},
                           {"shadowMode", shadows.mode},
                           {"shadowResolution", shadows.resolution}});
    }
};
