#pragma once
#include "core/hierarchy.hpp"
#include "terrain/terrain.hpp"
#include <stdexcept>
#include <utility>

namespace Terrains {
// Clickable perimeter anchors are ordered clockwise from the upper-left corner,
// followed by the four edge centers. Terrain data uses +X to the right and +Z down.
enum class TileHandle : int {
    TopLeft,
    TopRight,
    BottomRight,
    BottomLeft,
    Top,
    Right,
    Bottom,
    Left
};

struct TileAttachment {
    int sourceX = 0, sourceZ = 0;
    float tileX = 0, tileZ = 0;
};

inline TileAttachment tileAttachment(TileHandle handle, int sourceLast, float tileSize) {
    if (sourceLast < 1 || !std::isfinite(tileSize) || tileSize <= 0) {
        throw std::runtime_error("Invalid terrain tile attachment");
    }
    const int middle = sourceLast / 2;
    const float half = tileSize * .5f;
    switch (handle) {
    case TileHandle::TopLeft:
        return {0, 0, tileSize, tileSize};
    case TileHandle::TopRight:
        return {sourceLast, 0, 0, tileSize};
    case TileHandle::BottomRight:
        return {sourceLast, sourceLast, 0, 0};
    case TileHandle::BottomLeft:
        return {0, sourceLast, tileSize, 0};
    case TileHandle::Top:
        return {middle, 0, half, tileSize};
    case TileHandle::Right:
        return {sourceLast, middle, 0, half};
    case TileHandle::Bottom:
        return {middle, sourceLast, half, 0};
    case TileHandle::Left:
        return {0, middle, tileSize, half};
    }
    throw std::runtime_error("Invalid terrain tile handle");
}

inline Transform adjacentTileTransform(const Transform& sourceTransform,
                                      const Data& sourceData,
                                      TileHandle handle,
                                      float tileSize = 128.f) {
    if (sourceData.resolution < 2 ||
        sourceData.heights.size() !=
            std::size_t(sourceData.resolution) * std::size_t(sourceData.resolution)) {
        throw std::runtime_error("Invalid source terrain data");
    }
    const int sourceLast = sourceData.resolution - 1;
    const auto attachment = tileAttachment(handle, sourceLast, tileSize);
    const Vec3 localSource = point(sourceData, attachment.sourceX, attachment.sourceZ);
    const auto rotation = normalize(sourceTransform.rotation);
    const Vec3 worldAnchor =
        sourceTransform.position + rotateVector(rotation, localSource * sourceTransform.scale);
    const Vec3 localTileAnchor{attachment.tileX, 0, attachment.tileZ};
    Transform result;
    result.rotation = rotation;
    result.position = worldAnchor - rotateVector(rotation, localTileAnchor);
    if (!std::isfinite(result.position.x) || !std::isfinite(result.position.y) ||
        !std::isfinite(result.position.z)) {
        throw std::runtime_error("Terrain tile placement is not finite");
    }
    return result;
}

inline Entity addAdjacentTile(World& world, Entity source, TileHandle handle) {
    if (!world.alive(source) || !world.has<Terrain>(source) || !world.has<Transform>(source)) {
        return {};
    }
    const auto& sourceTerrain = world.get<Terrain>(source);
    if (!sourceTerrain.data) {
        throw std::runtime_error("Source terrain data unavailable");
    }
    Terrain addedTerrain;
    auto addedTransform = adjacentTileTransform(
        world.get<Transform>(source), *sourceTerrain.data, handle, addedTerrain.data->size);

    const Entity entity = world.create();
    try {
        world.add(entity, ObjectName{"Terrain"});
        world.add(entity, addedTransform);
        world.add(entity, std::move(addedTerrain));
    } catch (...) {
        if (world.alive(entity)) {
            world.destroy(entity);
        }
        throw;
    }
    return entity;
}
} // namespace Terrains
