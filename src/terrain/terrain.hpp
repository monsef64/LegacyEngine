#pragma once
#include "core/math.hpp"
#include "materials/material.hpp"
#include "memory/resource_lease.hpp"
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <limits>
#include <string>
#include <vector>
namespace Terrains {
template <class T>
using PayloadVector = std::vector<T, LowMemory::TrackedAllocator<T, LowMemory::Tag::Level>>;
template <class... Args> inline std::shared_ptr<struct Data> makeData(Args&&... args);
inline constexpr int chunkCells = 16;
inline std::string treePrefabError;
inline unsigned nextRevision() {
    static std::atomic<unsigned> value{1};
    return value.fetch_add(1);
}
struct CornerOffset {
    float x = 0;
    float z = 0;
};
inline bool operator==(CornerOffset a, CornerOffset b) {
    return a.x == b.x && a.z == b.z;
}
inline bool operator!=(CornerOffset a, CornerOffset b) {
    return !(a == b);
}
struct Layer {
    std::string texture;
    Vec3 color{.4f, .55f, .25f};
    float tiling = 8;
    std::string normalMap, material;
    float normalStrength = 1;
    mutable LowMemory::ResourceLease textureLease;
    mutable std::shared_ptr<const MaterialProperties> materialLease;
};
struct FoliagePrototype {
    bool billboard = false; // Optional upright camera-facing grass; crossed cards remain default.
    std::string asset;
    Vec3 color{1, 1, 1};
    float width = 1, height = 1, minScale = .8f, maxScale = 1.2f, distance = 80;
    mutable LowMemory::ResourceLease textureLease;
    mutable std::string geometryKey;
    mutable std::shared_ptr<const void> geometryLease; // typed renderer-owned foliage bundle
};
struct FoliageInstance {
    float x = 0, z = 0, scale = 1, yaw = 0;
    int prototype = 0;
};
struct Data {
    PayloadVector<FoliagePrototype> grassTypes, treeTypes;
    PayloadVector<FoliageInstance> grass, trees;

    int resolution = 129;
    float size = 128;
    // Horizontal offsets of the four independently movable perimeter corners:
    // top-left, top-right, bottom-right, bottom-left. Only perimeter samples move;
    // displacement is interpolated linearly along both neighboring boundaries.
    std::array<CornerOffset, 4> corners{};
    float textureSize = 128; // Reference span for layer repeats, independent of geometry size.
    std::string lightmap;
    mutable LowMemory::ResourceLease lightmapLease;
    PayloadVector<float> heights = PayloadVector<float>(129 * 129, 0);
    PayloadVector<std::array<float, 4>> weights =
        PayloadVector<std::array<float, 4>>(129 * 129, {1, 0, 0, 0});
    std::array<Layer, 4> layers{{{"", {.3f, .5f, .2f}, 8},
                                 {"", {.4f, .3f, .2f}, 8},
                                 {"", {.5f, .5f, .5f}, 8},
                                 {"", {.85f, .85f, .8f}, 8}}};
    unsigned identity = nextRevision(), revision = 0, shapeRevision = 0;
    PayloadVector<unsigned> chunks = PayloadVector<unsigned>(64, 0);
    PayloadVector<unsigned> heightChunks = PayloadVector<unsigned>(64, 0);
    struct Bounds {
        unsigned revision = ~0u;
        Vec3 center, extent;
        float radius = 0;
    };
    mutable PayloadVector<Bounds> bounds = PayloadVector<Bounds>(64);
};
template <class... Args> inline std::shared_ptr<Data> makeData(Args&&... args) {
    return std::allocate_shared<Data>(LowMemory::TrackedAllocator<Data, LowMemory::Tag::Level>{},
                                      std::forward<Args>(args)...);
}
inline int chunkCount(const Data& d) {
    return (d.resolution - 1) / chunkCells;
}
inline void invalidate(Data& d) {
    d.revision = nextRevision();
    d.shapeRevision = d.revision;
    d.chunks.assign(chunkCount(d) * chunkCount(d), d.revision);
    d.heightChunks = d.chunks;
    d.bounds.assign(d.chunks.size(), {});
}
inline bool edged(const Data& d) {
    return std::any_of(d.corners.begin(), d.corners.end(), [](const CornerOffset& v) {
        return v.x != 0 || v.z != 0;
    });
}
// Unwarped grid coordinate. Corner offsets affect only the perimeter vertices.
inline float coordinate(const Data& d, int index, bool /*z*/) {
    return index * d.size / (d.resolution - 1);
}
inline float sampleIndex(const Data& d, float position, bool /*z*/) {
    return std::clamp(position / (d.size / (d.resolution - 1)),
                      0.f,
                      float(d.resolution - 1));
}
inline Vec3 point(const Data& d,
                  int x,
                  int z,
                  const std::array<CornerOffset, 4>& corners) {
    const int last = d.resolution - 1;
    const float cell = d.size / last;
    float px = x * cell, pz = z * cell;
    auto mix = [](float a, float b, float t) { return a + (b - a) * t; };
    if (z == 0) {
        const float t = float(x) / last;
        px += mix(corners[0].x, corners[1].x, t);
        pz += mix(corners[0].z, corners[1].z, t);
    } else if (z == last) {
        const float t = float(x) / last;
        px += mix(corners[3].x, corners[2].x, t);
        pz += mix(corners[3].z, corners[2].z, t);
    } else if (x == 0) {
        const float t = float(z) / last;
        px += mix(corners[0].x, corners[3].x, t);
        pz += mix(corners[0].z, corners[3].z, t);
    } else if (x == last) {
        const float t = float(z) / last;
        px += mix(corners[1].x, corners[2].x, t);
        pz += mix(corners[1].z, corners[2].z, t);
    }
    return {px, d.heights[z * d.resolution + x], pz};
}
inline Vec3 point(const Data& d, int x, int z) {
    return point(d, x, z, d.corners);
}
struct FootprintBounds {
    float minX = 0, maxX = 0, minZ = 0, maxZ = 0;
};
inline FootprintBounds footprintBounds(const Data& d) {
    const int last = d.resolution - 1;
    const float cell = d.size / last;
    FootprintBounds result{cell, d.size - cell, cell, d.size - cell};
    for (const auto& p : {point(d, 0, 0),
                          point(d, last, 0),
                          point(d, last, last),
                          point(d, 0, last)}) {
        result.minX = std::min(result.minX, p.x);
        result.maxX = std::max(result.maxX, p.x);
        result.minZ = std::min(result.minZ, p.z);
        result.maxZ = std::max(result.maxZ, p.z);
    }
    return result;
}
inline float crossXZ(Vec3 a, Vec3 b, Vec3 c) {
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}
inline bool validCornerOffsets(const Data& d, const std::array<CornerOffset, 4>& corners) {
    if (d.resolution < 2 || !std::isfinite(d.size) || d.size <= 0 ||
        d.heights.size() != std::size_t(d.resolution) * d.resolution) {
        return false;
    }
    for (const auto& v : corners) {
        if (!std::isfinite(v.x) || !std::isfinite(v.z) || std::abs(v.x) > 10000 ||
            std::abs(v.z) > 10000) {
            return false;
        }
    }
    const int last = d.resolution - 1;
    const float epsilon = std::max(1e-5f, d.size * d.size * 1e-8f);
    const float cell = d.size / last;
    const std::array<Vec3, 4> perimeter{{point(d, 0, 0, corners),
                                        point(d, last, 0, corners),
                                        point(d, last, last, corners),
                                        point(d, 0, last, corners)}};
    float minX = cell, maxX = d.size - cell, minZ = cell, maxZ = d.size - cell;
    for (const auto& p : perimeter) {
        if (p.x < -10000.f || p.x > 10000.f || p.z < -10000.f || p.z > 10000.f) {
            return false;
        }
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minZ = std::min(minZ, p.z);
        maxZ = std::max(maxZ, p.z);
    }
    if (maxX - minX > 20000.f + 1e-3f || maxZ - minZ > 20000.f + 1e-3f) {
        return false;
    }
    // Keep the outer perimeter a convex quad. This makes footprint tests and
    // the warped boundary-strip triangulation agree for all corner placements.
    for (int i = 0; i < 4; ++i) {
        if (crossXZ(perimeter[i], perimeter[(i + 1) % 4], perimeter[(i + 2) % 4]) <= epsilon) {
            return false;
        }
    }
    for (int x = 0; x < last; ++x) {
        for (int z = 0; z < last; ++z) {
            if (x != 0 && x != last - 1 && z != 0 && z != last - 1) {
                continue;
            }
            const auto a = point(d, x, z, corners), b = point(d, x + 1, z, corners),
                       c = point(d, x, z + 1, corners), e = point(d, x + 1, z + 1, corners);
            // Both terrain triangles must keep the original winding. This guards
            // against folded boundary strips and self-intersecting corner drags.
            if (crossXZ(a, c, b) >= -epsilon || crossXZ(b, c, e) >= -epsilon) {
                return false;
            }
        }
    }
    return true;
}
inline bool contains(const Data& d, float x, float z) {
    if (!std::isfinite(x) || !std::isfinite(z)) {
        return false;
    }
    const int last = d.resolution - 1;
    const std::array<Vec3, 4> corners{{point(d, 0, 0),
                                       point(d, last, 0),
                                       point(d, last, last),
                                       point(d, 0, last)}};
    const float epsilon = std::max(1e-4f, d.size * 1e-6f);
    for (int i = 0; i < 4; ++i) {
        const auto& a = corners[i];
        const auto& b = corners[(i + 1) % 4];
        if (crossXZ(a, b, {x, 0, z}) < -epsilon) {
            return false;
        }
    }
    return true;
}
inline bool barycentricXZ(Vec3 p, Vec3 a, Vec3 b, Vec3 c, float& wa, float& wb, float& wc) {
    const float determinant = crossXZ(a, b, c);
    if (std::abs(determinant) < 1e-10f) {
        return false;
    }
    wb = ((p.x - a.x) * (c.z - a.z) - (p.z - a.z) * (c.x - a.x)) / determinant;
    wc = ((b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x)) / determinant;
    wa = 1.f - wb - wc;
    constexpr float tolerance = 1e-4f;
    return wa >= -tolerance && wb >= -tolerance && wc >= -tolerance;
}
inline float height(const Data& d, float x, float z) {
    if (!contains(d, x, z)) {
        return 0.f;
    }
    const float cell = d.size / (d.resolution - 1);
    const int last = d.resolution - 1;
    auto sampleCell = [&](int ix, int iz, float& result) {
        const auto a = point(d, ix, iz), b = point(d, ix + 1, iz),
                   c = point(d, ix, iz + 1), e = point(d, ix + 1, iz + 1);
        float wa = 0, wb = 0, wc = 0;
        const Vec3 query{x, 0, z};
        if (barycentricXZ(query, a, c, b, wa, wb, wc)) {
            result = wa * a.y + wb * c.y + wc * b.y;
            return true;
        }
        if (barycentricXZ(query, b, c, e, wa, wb, wc)) {
            result = wa * b.y + wb * c.y + wc * e.y;
            return true;
        }
        return false;
    };
    // The unchanged interior remains a regular grid, so most foliage samples
    // take this constant-time path. Only the four perimeter strips need a
    // triangle search because their world-space coordinates are warped.
    if (x >= cell && x <= d.size - cell && z >= cell && z <= d.size - cell) {
        const float fx = x / cell, fz = z / cell;
        const int ix = std::clamp(int(fx), 1, last - 2), iz = std::clamp(int(fz), 1, last - 2);
        const float u = fx - ix, v = fz - iz;
        const float a = d.heights[iz * d.resolution + ix],
                    b = d.heights[iz * d.resolution + ix + 1],
                    c = d.heights[(iz + 1) * d.resolution + ix],
                    e = d.heights[(iz + 1) * d.resolution + ix + 1];
        return u + v <= 1 ? a * (1 - u - v) + b * u + c * v
                          : b * (1 - v) + c * (1 - u) + e * (u + v - 1);
    }
    float sampled = 0;
    const bool top = z < cell, bottom = z > d.size - cell;
    const bool left = x < cell, right = x > d.size - cell;
    if (top) {
        for (int ix = 0; ix < last; ++ix) {
            if (sampleCell(ix, 0, sampled)) return sampled;
        }
    }
    if (bottom) {
        for (int ix = 0; ix < last; ++ix) {
            if (sampleCell(ix, last - 1, sampled)) return sampled;
        }
    }
    if (left) {
        for (int iz = 1; iz < last - 1; ++iz) {
            if (sampleCell(0, iz, sampled)) return sampled;
        }
    }
    if (right) {
        for (int iz = 1; iz < last - 1; ++iz) {
            if (sampleCell(last - 1, iz, sampled)) return sampled;
        }
    }
    // A valid point just inside the original footprint can sit on the boundary
    // strip even when floating-point rounding classifies it as exactly one cell
    // from an edge. Test all border cells as the conservative fallback.
    for (int ix = 0; ix < last; ++ix) {
        if (sampleCell(ix, 0, sampled) || sampleCell(ix, last - 1, sampled)) return sampled;
    }
    for (int iz = 1; iz < last - 1; ++iz) {
        if (sampleCell(0, iz, sampled) || sampleCell(last - 1, iz, sampled)) return sampled;
    }
    return 0.f;
}
inline Vec3 normal(const Data& d, int x, int z) {
    const int a = std::max(0, x - 1), b = std::min(d.resolution - 1, x + 1),
              c = std::max(0, z - 1), e = std::min(d.resolution - 1, z + 1);
    const Vec3 dx = (point(d, b, z) - point(d, a, z)) * (1.f / std::max(1, b - a));
    const Vec3 dz = (point(d, x, e) - point(d, x, c)) * (1.f / std::max(1, e - c));
    return normalize(cross(dz, dx));
}
} // namespace Terrains
struct Terrain {
    std::string asset;
    std::shared_ptr<Terrains::Data> data = Terrains::makeData();
    // Shared immutable snapshots; editor clones before modifying data.
    std::string loaded;
    unsigned savedRevision = 0;
    bool sculpting = false;
};

namespace Terrains {
inline const Data::Bounds& chunkBounds(const Data& d, int x, int z) {
    const int count = chunkCount(d);
    const int index = z * count + x;
    auto& b = d.bounds[index];
    if (b.revision != d.heightChunks[index]) {
        float minX = std::numeric_limits<float>::max(), minY = minX, minZ = minX;
        float maxX = std::numeric_limits<float>::lowest(), maxY = maxX, maxZ = maxX;
        for (int rz = z * chunkCells; rz <= z * chunkCells + chunkCells; ++rz) {
            for (int rx = x * chunkCells; rx <= x * chunkCells + chunkCells; ++rx) {
                const auto p = point(d, rx, rz);
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
                minZ = std::min(minZ, p.z);
                maxZ = std::max(maxZ, p.z);
            }
        }
        b.center = {(minX + maxX) * .5f, (minY + maxY) * .5f, (minZ + maxZ) * .5f};
        b.extent = {(maxX - minX) * .5f, (maxY - minY) * .5f, (maxZ - minZ) * .5f};
        b.radius = std::sqrt(dot(b.extent, b.extent));
        b.revision = d.heightChunks[index];
    }
    return b;
}
} // namespace Terrains
