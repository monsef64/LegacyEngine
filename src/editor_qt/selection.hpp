#pragma once
#include "core/hierarchy.hpp"
#include <algorithm>
#include <set>
#include <vector>

namespace QtSelection {
inline std::uint32_t key(Entity entity) {
    return std::uint32_t(entity.generation) << 16 | entity.index;
}
inline std::vector<Entity> clean(World& world, const std::vector<Entity>& entities) {
    std::set<std::uint32_t> seen;
    std::vector<Entity> result;
    for (const auto entity : entities) {
        if (world.has<Transform>(entity) && !world.has<TerrainTreeMember>(entity) &&
            seen.insert(key(entity)).second) {
            result.push_back(entity);
        }
    }
    return result;
}
inline std::vector<Entity> roots(World& world, const std::vector<Entity>& entities) {
    const auto selected = clean(world, entities);
    std::set<std::uint32_t> keys;
    for (auto entity : selected) {
        keys.insert(key(entity));
    }
    std::vector<Entity> result;
    for (auto entity : selected) {
        bool nested = false;
        auto parent = getParent(world, entity);
        for (std::size_t depth = 0; parent != Entity{} && depth < world.entitySlotCount();
             ++depth) {
            if (keys.count(key(parent))) {
                nested = true;
                break;
            }
            parent = getParent(world, parent);
        }
        if (!nested) {
            result.push_back(entity);
        }
    }
    return result;
}
} // namespace QtSelection
