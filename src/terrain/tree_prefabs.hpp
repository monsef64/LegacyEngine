#pragma once
#include "prefabs/prefab.hpp"
#include "terrain/terrain.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <vector>

namespace Terrains {
// Painted prefab trees are ordinary derived ECS hierarchies: the usual renderer
// can batch matching meshes, and physics sees exactly the authored Colliders.
// Placement records remain the only saved source of truth (including .terrain).
class TreePrefabs {
    using Clock = std::chrono::steady_clock;
    struct Prototype {
        Clock::time_point checked{};
        std::filesystem::file_time_type stamp{};
        std::uintmax_t bytes = 0;
        std::unique_ptr<World> world;
        Entity root{};
        std::string error;
    };
    struct TerrainStamp {
        Entity entity{};
        unsigned identity = 0, revision = 0;
        std::uint64_t assetHash = 0;
        Transform pose{};
        bool hasTransform = false;
    };
    std::map<std::string, Prototype> prototypes_;
    std::vector<TerrainStamp> terrainState_, terrainScratch_;
    bool hasTerrainState_ = false, pending_ = false;
    std::filesystem::path assetRoot_;
    std::string lastError_;
    static std::uint64_t hashAsset(const std::string& asset) {
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char byte : asset) {
            hash = (hash ^ byte) * 1099511628211ull;
        }
        return hash ^ std::uint64_t(asset.size());
    }
    static bool samePose(const Transform& a, const Transform& b) {
        return a.position == b.position && a.rotation == b.rotation && a.scale == b.scale &&
               a.isStatic == b.isStatic;
    }
    bool captureTerrainState(const World& world) {
        terrainScratch_.clear();
        world.eachReadOnly<Terrain>([&](Entity entity, const Terrain& terrain) {
            if (world.has<TerrainTreeMember>(entity)) {
                return;
            }
            TerrainStamp stamp;
            stamp.entity = entity;
            stamp.identity = terrain.data ? terrain.data->identity : 0;
            stamp.revision = terrain.data ? terrain.data->revision : 0;
            stamp.assetHash = hashAsset(terrain.asset);
            if (const auto* transform = world.tryGet<Transform>(entity)) {
                stamp.pose = *transform;
                stamp.hasTransform = true;
            }
            terrainScratch_.push_back(stamp);
        });
        if (hasTerrainState_ && terrainScratch_.size() == terrainState_.size()) {
            bool same = true;
            for (std::size_t i = 0; i < terrainScratch_.size(); ++i) {
                const auto& a = terrainScratch_[i];
                const auto& b = terrainState_[i];
                same &= a.entity == b.entity && a.identity == b.identity &&
                        a.revision == b.revision && a.assetHash == b.assetHash &&
                        a.hasTransform == b.hasTransform &&
                        (!a.hasTransform || samePose(a.pose, b.pose));
            }
            if (same) {
                return false;
            }
        }
        terrainState_.swap(terrainScratch_);
        hasTerrainState_ = true;
        return true;
    }
    bool prototypeCheckDue() const {
        const auto now = Clock::now();
        return std::any_of(prototypes_.begin(), prototypes_.end(), [&](const auto& item) {
            return item.second.checked == Clock::time_point{} ||
                   now - item.second.checked >= std::chrono::seconds(1);
        });
    }
    static std::uint64_t id(Entity e) {
        return (std::uint64_t(e.generation) << 32) | e.index;
    }
    Prototype&
    prototype(AssetManager& assets, const std::string& path, const ProjectIO::Meshes& meshes) {
        auto& p = prototypes_[path];
        const auto now = Clock::now();
        if (p.checked != Clock::time_point{} && now - p.checked < std::chrono::seconds(1)) {
            return p;
        }
        p.checked = now;
        try {
            const auto file = assets.resolve(path);
            const auto stamp = std::filesystem::last_write_time(file);
            const auto bytes = std::filesystem::file_size(file);
            if (!p.world || stamp != p.stamp || bytes != p.bytes) {
                auto loaded = Prefabs::load(assets, path, meshes);
                const auto root = Prefabs::root(*loaded);
                // Root translation is the prefab's editor placement, not an
                // offset to repeat on every painted tree. Preserve its rotation
                // and scale, and preserve every child's relative pose.
                loaded->get<Transform>(root).position = {};
                updateHierarchy(*loaded);
                p.world = std::move(loaded);
                p.root = root;
                p.stamp = stamp;
                p.bytes = bytes;
            }
            p.error.clear();
        } catch (const std::exception& e) {
            p.world.reset();
            p.error = e.what();
        }
        return p;
    }
    static std::string
    key(const FoliageInstance& instance, const FoliagePrototype& type, const Prototype& source) {
        std::string result = type.asset;
        result += '\0';
        auto scalar = [&](auto value) {
            result.append(reinterpret_cast<const char*>(&value), sizeof(value));
        };
        scalar(instance.x);
        scalar(instance.z);
        scalar(instance.scale);
        scalar(instance.yaw);
        scalar(type.width);
        scalar(type.height);
        scalar(type.color.x);
        scalar(type.color.y);
        scalar(type.color.z);
        scalar(source.stamp.time_since_epoch().count());
        scalar(source.bytes);
        return result;
    }
    static Entity create(World& world,
                         Entity terrain,
                         const Prototype& prototype,
                         const FoliagePrototype& type,
                         const std::string& reuseKey,
                         const AssetManager& assets) {
        // Prefab cloning may allocate several entities. Roll back all new slots
        // on failure, leaving the original terrain and other placements intact.
        // entities() is slot-sorted: a vector avoids a tree allocation per live
        // entity on the successful path; binary search is needed only on failure.
        const auto before = world.entities();
        try {
            const auto wrapper = world.create();
            world.add(wrapper, Transform{});
            world.add(wrapper, TerrainTreeMember{terrain, wrapper, reuseKey});
            const auto root = Prefabs::clone(*prototype.world, prototype.root, world);
            const auto nodes = Prefabs::tree(world, root);
            for (auto e : nodes) {
                world.add(e, TerrainTreeMember{terrain, wrapper, {}});
                if (auto* mesh = world.tryGet<MeshRenderer>(e);
                    mesh && type.color != Vec3{1, 1, 1}) {
                    MaterialProperties material;
                    material.color = mesh->color;
                    if (!mesh->material.empty()) {
                        try {
                            material = loadMaterial(assets, mesh->material);
                        } catch (const std::exception&) {
                        }
                    }
                    material = applyMaterialOverrides(
                        material, mesh->materialValues, mesh->materialOverrides);
                    mesh->materialValues.color = material.color * type.color;
                    mesh->materialOverrides |= MaterialColor;
                }
            }
            if (!setParent(world, root, wrapper)) {
                throw std::runtime_error("Cannot parent terrain prefab tree");
            }
            return wrapper;
        } catch (...) {
            for (auto e : world.entities()) {
                const auto original = std::lower_bound(
                    before.begin(), before.end(), e.index, [](Entity value, std::uint32_t index) {
                        return value.index < index;
                    });
                if (original == before.end() || *original != e) {
                    world.destroy(e);
                }
            }
            throw;
        }
    }

  public:
    bool streaming() const {
        return pending_;
    }
    // Returns true when this update propagated hierarchy changes itself.
    bool update(World& world, AssetManager& assets, const ProjectIO::Meshes& meshes) {
        const bool rootChanged = assetRoot_ != assets.root;
        if (rootChanged) {
            prototypes_.clear();
            assetRoot_ = assets.root;
            hasTerrainState_ = false;
        }
        const bool terrainChanged = captureTerrainState(world);
        if (!rootChanged && !terrainChanged && !pending_ && !prototypeCheckDue()) {
            return false;
        }
        pending_ = false;
        std::string error;
        using Key = std::pair<std::uint64_t, std::string>;
        std::multimap<Key, Entity> existing;
        std::vector<Entity> terrains, orphaned;
        world.eachReadOnly<Terrain>([&](Entity e, const Terrain&) {
            // Do not recursively expand a terrain embedded inside a tree prefab.
            if (!world.has<TerrainTreeMember>(e)) {
                terrains.push_back(e);
            }
        });
        world.eachReadOnly<TerrainTreeMember>([&](Entity e, const TerrainTreeMember& member) {
            if (!world.alive(member.terrain) || !world.has<Terrain>(member.terrain) ||
                !world.alive(member.anchor)) {
                orphaned.push_back(e);
            } else if (e == member.anchor) {
                existing.emplace(Key{id(member.terrain), member.key}, e);
            }
        });
        for (auto e : orphaned) {
            world.destroy(e);
        }
        std::set<std::string> usedPrototypes, failedPrototypes;
        unsigned created = 0;
        for (auto owner : terrains) {
            const auto data = world.get<Terrain>(owner).data;
            const auto* transform = world.tryGet<Transform>(owner);
            if (!data || !transform) {
                continue;
            }
            const Transform pose = *transform;
            for (const auto& instance : data->trees) {
                if (instance.prototype < 0 ||
                    std::size_t(instance.prototype) >= data->treeTypes.size()) {
                    continue;
                }
                const auto& type = data->treeTypes[instance.prototype];
                if (!Prefabs::asset(type.asset)) {
                    continue;
                }
                usedPrototypes.insert(type.asset);
                auto& source = prototype(assets, type.asset, meshes);
                if (!source.world) {
                    if (error.empty()) {
                        error = source.error;
                    }
                    continue;
                }
                const auto reuseKey = key(instance, type, source);
                auto found = existing.find(Key{id(owner), reuseKey});
                Entity wrapper;
                if (found != existing.end()) {
                    wrapper = found->second;
                    existing.erase(found);
                } else {
                    // Bound creation work; large forests stream in across frames.
                    if (failedPrototypes.count(type.asset)) {
                        continue;
                    }
                    if (created >= 16) {
                        pending_ = true;
                        continue;
                    }
                    ++created;
                    try {
                        wrapper = create(world, owner, source, type, reuseKey, assets);
                    } catch (const std::exception& e) {
                        failedPrototypes.insert(type.asset);
                        if (error.empty()) {
                            error = e.what();
                        }
                        continue;
                    }
                }
                auto& placement = world.get<Transform>(wrapper);
                placement.position =
                    pose.position +
                    rotateVector(
                        pose.rotation,
                        Vec3{instance.x, height(*data, instance.x, instance.z), instance.z} *
                            pose.scale);
                placement.rotation =
                    composeRotation(pose.rotation, axisAngle({0, 1, 0}, instance.yaw));
                placement.scale = pose.scale * Vec3{type.width * instance.scale,
                                                    type.height * instance.scale,
                                                    type.width * instance.scale};
                placement.isStatic = pose.isStatic;
                // The target pose already includes this frame's terrain transform;
                // refresh the parent snapshot to avoid applying that delta twice.
                world.add(wrapper, Parent{owner, pose});
            }
        }
        for (const auto& item : existing) {
            if (world.alive(item.second)) {
                destroyHierarchy(world, item.second);
            }
        }
        for (auto it = prototypes_.begin(); it != prototypes_.end();) {
            if (!usedPrototypes.count(it->first)) {
                it = prototypes_.erase(it);
            } else {
                ++it;
            }
        }
        updateHierarchy(world);
        treePrefabError = error;
        if (error != lastError_) {
            if (!error.empty()) {
                SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Terrain tree prefab: %s", error.c_str());
            }
            lastError_ = std::move(error);
        }
        return true;
    }
};
} // namespace Terrains
