#pragma once
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include <algorithm>
#include <vector>

// Primary selection drives the Inspector; the remaining rows are a batch selection.
inline std::vector<Entity> hierarchySelection;
inline Entity hierarchyPrimary;
inline void syncHierarchySelection(World& world, Entity primary) {
    hierarchySelection.erase(std::remove_if(hierarchySelection.begin(),
                                            hierarchySelection.end(),
                                            [&](Entity e) { return !world.alive(e); }),
                             hierarchySelection.end());
    if (primary != hierarchyPrimary) {
        hierarchySelection.clear();
        if (world.alive(primary)) {
            hierarchySelection.push_back(primary);
        }
    }
    hierarchyPrimary = primary;
}
inline std::vector<Entity> hierarchyBatch(World& world, Entity fallback) {
    if (std::find(hierarchySelection.begin(), hierarchySelection.end(), fallback) ==
        hierarchySelection.end()) {
        return {fallback};
    }
    std::vector<Entity> roots;
    for (auto e : hierarchySelection) {
        bool nested = false;
        for (auto parent = getParent(world, e); parent != Entity{};
             parent = getParent(world, parent)) {
            if (std::find(hierarchySelection.begin(), hierarchySelection.end(), parent) !=
                hierarchySelection.end()) {
                nested = true;
                break;
            }
        }
        if (!nested && world.alive(e)) {
            roots.push_back(e);
        }
    }
    return roots;
}
