#pragma once
#include "core/hierarchy.hpp"
namespace Winds {
inline Wind active(World& world) {
    Wind result;
    result.strength = 0;
    bool found = false;
    world.eachReadOnly<Wind>([&](Entity e, const Wind& wind) {
        if (!found && wind.enabled && wind.valid() && isActive(world, e)) {
            result = wind;
            found = true;
        }
    });
    return result;
}
inline Vec3 direction(const Wind& wind) {
    const float length =
        std::sqrt(wind.directionX * wind.directionX + wind.directionZ * wind.directionZ);
    return length > .0001f ? Vec3{wind.directionX / length, 0, wind.directionZ / length} : Vec3{};
}
} // namespace Winds
