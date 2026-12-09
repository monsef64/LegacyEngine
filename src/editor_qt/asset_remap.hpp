#pragma once
#include "assets/assets.hpp"
#include "assets/subasset.hpp"
#include "core/components.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "project/json_io.hpp"
#include <set>
#include <string>
#include <vector>

// Dependency-preserving rename/move support. Rewrites literal project-relative
// references only; dynamic/constructed script paths and compressed/encoded
// members that do not contain the literal path cannot be discovered here.
namespace QtAssetRemap {
struct Result {
    bool sceneChanged = false;
    std::set<std::string> rewritten;
    std::vector<std::string> warnings;
};

inline bool remapPath(std::string& path,
                      const std::string& source,
                      const std::string& destination,
                      bool directory) {
    if (path == source ||
        (embeddedAsset(path) && assetContainerPath(path).generic_string() == source)) {
        path = destination + (embeddedAsset(path) ? path.substr(path.find('#')) : std::string{});
        return true;
    }
    if (directory && path.size() > source.size() && path.compare(0, source.size(), source) == 0 &&
        path[source.size()] == '/') {
        path = destination + path.substr(source.size());
        return true;
    }
    return false;
}

inline bool remapWorld(World& world,
                       const AssetManager& assets,
                       const std::string& source,
                       const std::string& destination,
                       bool directory) {
    bool changed = false;
    auto path = [&](std::string& value) {
        return remapPath(value, source, destination, directory);
    };
    world.each<MeshRenderer>([&](Entity, MeshRenderer& mesh) {
        if (path(mesh.model)) {
            mesh.modelLease.reset();
            mesh.meshLease = {};
            mesh.shaderLease = {};
            mesh.mesh = {};
            changed = true;
        }
        if (path(mesh.lightmap)) {
            changed = true;
        }
        if (path(mesh.material)) {
            mesh.materialLease.reset();
            mesh.textureLease = {};
            changed = true;
        }
        changed |= path(mesh.materialValues.texture);
        changed |= path(mesh.materialValues.normalMap);
    });
    world.each<Terrain>([&](Entity, Terrain& terrain) {
        if (path(terrain.asset)) {
            terrain.loaded = assets.resolve(terrain.asset).generic_string();
            changed = true;
        }
        if (terrain.data) {
            bool copy = false;
            for (const auto& layer : terrain.data->layers) {
                auto value = layer.texture;
                copy |= path(value);
                value = layer.normalMap;
                copy |= path(value);
                value = layer.material;
                copy |= path(value);
            }
            for (const auto* types : {&terrain.data->grassTypes, &terrain.data->treeTypes}) {
                for (const auto& type : *types) {
                    auto value = type.asset;
                    copy |= path(value);
                }
            }
            auto atlas = terrain.data->lightmap;
            copy |= path(atlas);
            if (copy) {
                if (!terrain.data.unique()) {
                    terrain.data = Terrains::makeData(*terrain.data);
                }
                for (auto& layer : terrain.data->layers) {
                    path(layer.texture);
                    path(layer.normalMap);
                    path(layer.material);
                }
                for (auto* types : {&terrain.data->grassTypes, &terrain.data->treeTypes}) {
                    for (auto& type : *types) {
                        if (path(type.asset)) {
                            type.geometryLease.reset();
                            type.geometryKey.clear();
                            type.textureLease = {};
                        }
                    }
                }
                path(terrain.data->lightmap);
                terrain.data->revision = Terrains::nextRevision();
                changed = true;
            }
        }
    });
    world.each<Collider>([&](Entity, Collider& collider) { changed |= path(collider.model); });
    world.each<LightShafts>([&](Entity, LightShafts& shafts) { changed |= path(shafts.texture); });
    auto remapLight = [&](Entity, auto& light) {
        changed |= path(light.cookie);
        changed |= path(light.bake);
    };
    world.each<DirectionalLight>(remapLight);
    world.each<PointLight>(remapLight);
    world.each<SpotLight>(remapLight);
    world.each<ParticleSystem>(
        [&](Entity, ParticleSystem& particles) { changed |= path(particles.texture); });
    world.each<Animation>([&](Entity, Animation& animation) {
        changed |= path(animation.clip);
        changed |= path(animation.model);
    });
    world.each<LuauScript>([&](Entity, LuauScript& script) {
        for (auto* item : scriptSlots(script)) {
            changed |= path(item->path);
        }
    });
    world.each<Animator>([&](Entity, Animator& animator) { changed |= path(animator.controller); });
    world.each<PrefabInstance>([&](Entity, PrefabInstance& link) { changed |= path(link.asset); });
    world.each<AudioSource>([&](Entity, AudioSource& audio) { changed |= path(audio.clip); });
    world.each<Skybox>([&](Entity, Skybox& sky) {
        for (auto* value : {&sky.right,
                            &sky.left,
                            &sky.top,
                            &sky.bottom,
                            &sky.front,
                            &sky.back,
                            &sky.hdr,
                            &sky.cubemap}) {
            changed |= path(*value);
        }
    });
    return changed;
}

inline bool remapJsonValues(Json& value,
                            const std::string& key,
                            const std::string& source,
                            const std::string& destination,
                            bool directory) {
    bool changed = false;
    if (value.is_object()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            changed |= remapJsonValues(it.value(), it.key(), source, destination, directory);
        }
    } else if (value.is_array()) {
        for (auto& child : value) {
            changed |= remapJsonValues(child, key, source, destination, directory);
        }
    } else if (value.is_string()) {
        const std::string keys =
            "|subAssets|dataFolder|mesh|settings|material|texture|normalMap|cookie|bake|model|"
            "lightmap|clip|controller|asset|path|hdr|cubemap|right|left|top|bottom|front|back|";
        if (keys.find("|" + key + "|") == std::string::npos) {
            return false;
        }
        auto path = value.get<std::string>();
        if (remapPath(path, source, destination, directory)) {
            value = path;
            return true;
        }
    }
    return changed;
}

inline bool remapModelDocument(const AssetManager& assets,
                               const std::string& file,
                               const std::string& source,
                               const std::string& destination,
                               bool directory) {
    auto document = modelDocument(assets, file);
    bool changed = false;
    if (document.contains("subAssetNames") && document["subAssetNames"].is_object()) {
        Json names = Json::object();
        for (auto it = document["subAssetNames"].begin(); it != document["subAssetNames"].end();
             ++it) {
            auto path = it.key();
            changed |= remapPath(path, source, destination, directory);
            names[path] = it.value();
        }
        document["subAssetNames"] = std::move(names);
    }
    if (document.contains("subAssets")) {
        for (auto& entry : document["subAssets"]) {
            auto value = entry.get<std::string>();
            changed |= remapPath(value, source, destination, directory);
            entry = value;
        }
    }
    for (const char* key : {"dataFolder", "settings"}) {
        if (document.contains(key)) {
            auto value = document.at(key).get<std::string>();
            changed |= remapPath(value, source, destination, directory);
            document[key] = value;
        }
    }
    if (document.contains("parts")) {
        for (auto& part : document["parts"]) {
            for (const char* key : {"mesh", "material"}) {
                auto value = part.at(key).get<std::string>();
                changed |= remapPath(value, source, destination, directory);
                part[key] = value;
            }
        }
    }
    if (document.contains("embeddedAssets")) {
        for (auto& member : document["embeddedAssets"]) {
            for (const char* key : {"settings", "model"}) {
                if (member.contains(key)) {
                    auto value = member[key].get<std::string>();
                    changed |= remapPath(value, source, destination, directory);
                    member[key] = value;
                }
            }
        }
    }
    if (changed) {
        writeJsonFile(assets.resolve(file), document);
    }
    return changed;
}

inline Result remapProjectAssets(const AssetManager& assets,
                                 const std::string& source,
                                 const std::string& destination,
                                 bool directory,
                                 const std::string& skipFile) {
    Result result;
    auto isDocument = [](const std::string& extension) {
        return extension == ".leanim" || extension == ".prefab" || extension == ".level" ||
               extension == ".cubemap" || extension == ".terrain" || extension == ".controller";
    };
    for (const auto& file : assets.files()) {
        if (file == skipFile || file == source || file == source + ".import.json") {
            continue;
        }
        const auto extension = AssetManager::extension(file);
        if (isDocument(extension)) {
            try {
                auto document = readJsonFile(assets.resolve(file), 256 * 1024 * 1024);
                if (remapJsonValues(document, "", source, destination, directory)) {
                    writeJsonFile(assets.resolve(file), document);
                    AssetChanges::publish(assets.root, file);
                    result.rewritten.insert(file);
                }
            } catch (const std::exception& error) {
                result.warnings.push_back(file + ": " + error.what());
            }
        }
        if (modelAsset(file) && !sourceModelAsset(file) && !embeddedAsset(file)) {
            try {
                if (remapModelDocument(assets, file, source, destination, directory)) {
                    AssetChanges::publish(assets.root, file);
                    result.rewritten.insert(file);
                }
            } catch (const std::exception& error) {
                result.warnings.push_back(file + ": " + error.what());
            }
        }
        if (materialAsset(file)) {
            try {
                auto material = loadMaterial(assets, file);
                const bool changed = remapPath(material.texture, source, destination, directory) |
                                     remapPath(material.normalMap, source, destination, directory);
                if (changed) {
                    saveMaterial(assets, file, material);
                    AssetChanges::publish(assets.root, file);
                    result.rewritten.insert(file);
                }
            } catch (const std::exception& error) {
                result.warnings.push_back(file + ": " + error.what());
            }
        }
    }
    return result;
}
} // namespace QtAssetRemap
