#pragma once
#include "core/math.hpp"
#include "materials/material.hpp"
#include "memory/resource_lease.hpp"
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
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
    // Outward displacement of the four perimeter rows: -Z, +X, +Z, -X.
    // Interior samples retain their original horizontal positions.
    std::array<float, 4> edges{};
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
    return std::any_of(d.edges.begin(), d.edges.end(), [](float v) { return v != 0; });
}
inline float coordinate(const Data& d, int index, bool z) {
    if (index == 0) {
        return -d.edges[z ? 0 : 3];
    }
    if (index == d.resolution - 1) {
        return d.size + d.edges[z ? 2 : 1];
    }
    return index * d.size / (d.resolution - 1);
}
inline float sampleIndex(const Data& d, float position, bool z) {
    const float cell = d.size / (d.resolution - 1), lo = coordinate(d, 0, z),
                hi = coordinate(d, d.resolution - 1, z);
    if (position < cell) {
        return std::clamp((position - lo) / (cell - lo), 0.f, 1.f);
    }
    if (position > d.size - cell) {
        return float(d.resolution - 2) +
               std::clamp((position - (d.size - cell)) / (hi - (d.size - cell)), 0.f, 1.f);
    }
    return position / cell;
}
inline bool contains(const Data& d, float x, float z) {
    return x >= coordinate(d, 0, false) && x <= coordinate(d, d.resolution - 1, false) &&
           z >= coordinate(d, 0, true) && z <= coordinate(d, d.resolution - 1, true);
}
inline Vec3 point(const Data& d, int x, int z) {
    return {coordinate(d, x, false), d.heights[z * d.resolution + x], coordinate(d, z, true)};
}
inline float height(const Data& d, float x, float z) {
    const float fx = sampleIndex(d, x, false), fz = sampleIndex(d, z, true);
    const int ix = std::clamp(int(fx), 0, d.resolution - 2),
              iz = std::clamp(int(fz), 0, d.resolution - 2);
    const float u = fx - ix, v = fz - iz;
    const float a = d.heights[iz * d.resolution + ix], b = d.heights[iz * d.resolution + ix + 1],
                c = d.heights[(iz + 1) * d.resolution + ix],
                e = d.heights[(iz + 1) * d.resolution + ix + 1];
    return u + v <= 1 ? a * (1 - u - v) + b * u + c * v
                      : b * (1 - v) + c * (1 - u) + e * (u + v - 1);
}
inline Vec3 normal(const Data& d, int x, int z) {
    int a = std::max(0, x - 1), b = std::min(d.resolution - 1, x + 1), c = std::max(0, z - 1),
        e = std::min(d.resolution - 1, z + 1);
    return normalize(Vec3{-(d.heights[z * d.resolution + b] - d.heights[z * d.resolution + a]) /
                              (coordinate(d, b, false) - coordinate(d, a, false)),
                          1,
                          -(d.heights[e * d.resolution + x] - d.heights[c * d.resolution + x]) /
                              (coordinate(d, e, true) - coordinate(d, c, true))});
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
    int index = z * chunkCount(d) + x;
    auto& b = d.bounds[index];
    if (b.revision != d.heightChunks[index]) {
        float lo = 1e10f, hi = -1e10f;
        for (int rz = z * chunkCells; rz <= z * chunkCells + chunkCells; ++rz) {
            for (int rx = x * chunkCells; rx <= x * chunkCells + chunkCells; ++rx) {
                float h = d.heights[rz * d.resolution + rx];
                lo = std::min(lo, h);
                hi = std::max(hi, h);
            }
        }
        const float x0 = coordinate(d, x * chunkCells, false),
                    x1 = coordinate(d, (x + 1) * chunkCells, false);
        const float z0 = coordinate(d, z * chunkCells, true),
                    z1 = coordinate(d, (z + 1) * chunkCells, true);
        b.center = {(x0 + x1) * .5f, (lo + hi) * .5f, (z0 + z1) * .5f};
        b.extent = {(x1 - x0) * .5f, (hi - lo) * .5f, (z1 - z0) * .5f};
        b.radius = std::sqrt(dot(b.extent, b.extent));
        b.revision = d.heightChunks[index];
    }
    return b;
}
} // namespace Terrains
