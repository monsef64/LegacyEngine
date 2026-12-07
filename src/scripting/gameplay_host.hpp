#pragma once
#include "gameplay/raycast.hpp"
#include "levels/level_system.hpp"
#include "physics/physics.hpp"
#include "prefabs/prefab.hpp"
#include "project/layers.hpp"
#include "scripting/input_host.hpp"
#include "scripting/luau_runtime.hpp"
#include <cstdlib>

inline void configureScriptServices(LuauRuntime& runtime,
                                    World& world,
                                    AssetManager& assets,
                                    Physics& physics,
                                    LevelSystem& levels,
                                    const ProjectIO::Meshes& meshes,
                                    std::function<std::string()> saveIdentity) {
    runtime.setMeshes(meshes);
    sceneQuery = [&](World& w, Entity owner, const Raycast& query) {
        return queryScene(w, physics, owner, query);
    };
    ScriptServices services;
    configureScriptInput(services);
    services.componentQuery = [&](Entity owner, const Raycast& query) {
        return queryScene(world, physics, owner, query);
    };
    services.query = [&](Vec3 origin,
                         Vec3 direction,
                         float distance,
                         float radius,
                         unsigned mask,
                         bool triggers,
                         Entity ignored,
                         int mode) {
        auto filter = [&](Entity e) {
            const auto* c = world.tryGet<Collider>(e);
            return e != ignored && (triggers || !c || !c->isTrigger) &&
                   (mask & (1u << LayerSettings::effective(world, e))) != 0;
        };
        if (mode == 1) {
            return physics.overlapSphere(origin, radius, filter);
        }
        if (mode == 2) {
            return physics.raycastAll({origin, direction}, distance, filter);
        }
        RayHit hit;
        bool found = radius > 0
                         ? physics.sphereCast({origin, direction}, distance, radius, hit, filter)
                         : physics.raycast({origin, direction}, distance, hit, filter);
        return found ? std::vector<RayHit>{hit} : std::vector<RayHit>{};
    };
    services.checkBox = [&](Vec3 center, Vec3 size) { return physics.checkBox(center, size); };
    services.spawnPrefab = [&](const std::string& path, Vec3 position, Vec3 euler) {
        auto rotation = composeRotation(axisAngle({0, 1, 0}, radians(euler.y)),
                                        composeRotation(axisAngle({1, 0, 0}, radians(euler.x)),
                                                        axisAngle({0, 0, 1}, radians(euler.z))));
        return Prefabs::spawn(assets, path, world, meshes, position, rotation);
    };
    services.clone = [&](Entity e) { return Prefabs::clone(world, e, world); };
    services.levelRequest = [&](const std::string& name, int action) {
        return action == 1   ? levels.relative(1)
               : action == 2 ? levels.relative(-1)
               : action == 3 ? levels.unload(name)
                             : levels.load(name, true);
    };
    services.currentLevel = [&] { return levels.current(); };
    services.levelBusy = [&] { return levels.busy(); };
    auto saveFile = [saveIdentity] {
        const char* base = nullptr;
#ifdef _WIN32
        base = std::getenv("LOCALAPPDATA");
#else
        base = std::getenv("XDG_DATA_HOME");
#endif
        std::filesystem::path root;
        if (base && *base)
            root = base;
        else {
            const char* home = std::getenv("HOME");
            if (!home || !*home)
                throw std::runtime_error("User save directory unavailable");
            root = std::filesystem::path(home) / ".local/share";
        }
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : saveIdentity()) {
            hash ^= c;
            hash *= 1099511628211ull;
        }
        return root / "LegacyEngine" / ("game-" + std::to_string(hash)) / "save.json";
    };
    auto readSave = [saveFile] {
        auto file = saveFile();
        auto backup = file;
        backup += ".backup";
        if (!std::filesystem::exists(file) && std::filesystem::exists(backup)) {
            std::filesystem::rename(backup, file);
        }
        if (!std::filesystem::exists(file)) {
            return Json::object();
        }
        auto data = readJsonFile(file, 1024 * 1024);
        if (!data.is_object() || data.size() > 1024) {
            throw std::runtime_error("Invalid save data");
        }
        for (auto it = data.begin(); it != data.end(); ++it) {
            if (it.key().size() > 128 || !it.value().is_string() ||
                it.value().get_ref<const std::string&>().size() > 4096) {
                throw std::runtime_error("Invalid save entry");
            }
        }
        return data;
    };
    services.saveGet = [readSave](const std::string& key, const std::string& fallback) {
        auto data = readSave();
        return data.value(key, fallback);
    };
    services.saveHas = [readSave](const std::string& key) { return readSave().contains(key); };
    services.saveWrite = [readSave, saveFile](const std::string& key, const std::string* value) {
        auto data = readSave();
        if (value) {
            data[key] = *value;
        } else {
            data.erase(key);
        }
        if (data.size() > 1024 || data.dump().size() > 1024 * 1024) {
            throw std::runtime_error("Save data limit reached");
        }
#ifdef _WIN32
        // std::filesystem::rename cannot replace an existing file on Windows.
        auto file = saveFile(), backup = file;
        backup += ".backup";
        std::error_code ec;
        std::filesystem::remove(backup, ec);
        const bool existing = std::filesystem::exists(file);
        if (existing)
            std::filesystem::rename(file, backup);
        try {
            writeJsonFile(file, data);
        } catch (...) {
            if (existing) {
                std::error_code restore;
                std::filesystem::rename(backup, file, restore);
            }
            throw;
        }
        std::filesystem::remove(backup, ec);
#else
        writeJsonFile(saveFile(), data);
#endif
    };
    runtime.setServices(std::move(services));
}
inline void dispatchScriptContacts(LuauRuntime& runtime, const Physics& physics) {
    std::vector<ScriptContact> contacts;
    constexpr std::size_t limit = 4096;
    for (const auto& event : physics.triggerEvents) {
        if (contacts.size() == limit) {
            break;
        }
        contacts.push_back({event.receiver, event.other, event.phase, true});
    }
    for (const auto& event : physics.collisionEvents) {
        if (contacts.size() == limit) {
            break;
        }
        contacts.push_back({event.receiver, event.other, event.phase, false});
    }
    runtime.postPhysics(contacts);
}

// Coordinates are normalized within the displayed Game image, not the editor window.
inline Entity
scriptMousePick(World& world, const Physics& physics, float u, float v, bool enabled) {
    if (!enabled || !std::isfinite(u) || !std::isfinite(v) || u < 0 || u > 1 || v < 0 || v > 1) {
        return {};
    }
    auto camera = activeCamera(world);
    if (camera == Entity{}) {
        return {};
    }
    const auto& c = world.get<Camera>(camera);
    if (u < c.viewportX || u > c.viewportX + c.viewportWidth || v < c.viewportY ||
        v > c.viewportY + c.viewportHeight) {
        return {};
    }
    try {
        auto pose = recoilCameraPose(world, camera, world.get<Transform>(camera));
        Vec3 near = cameraScreenToWorld(pose, c, {u, v, 0}),
             far = cameraScreenToWorld(pose, c, {u, v, 1});
        auto direction = far - near;
        float distance = std::sqrt(dot(direction, direction));
        if (!std::isfinite(distance) || distance < 1e-6f) {
            return {};
        }
        RayHit hit;
        return physics.raycast({near, direction * (1 / distance)}, distance, hit) ? hit.entity
                                                                                  : Entity{};
    } catch (const std::exception&) {
        return {};
    }
}
