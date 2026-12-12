#pragma once
#include "../../third_party/stb/stb_image.h"
#include "core/hierarchy.hpp"
#include "terrain/terrain_brushes.hpp"
#include "terrain/terrain_io.hpp"
namespace Terrains {
inline void writable(Terrain& t) {
    if (!t.data) {
        throw std::runtime_error("Terrain asset unavailable");
    }
    if (!t.data.unique()) {
        t.data = makeData(*t.data);
    }
}
// Resize the horizontal footprint without resampling heights or changing texel density.
inline void resize(Terrain& terrain, float size) {
    if (!std::isfinite(size) || size < 1 || size > 10000) {
        throw std::runtime_error("Terrain size must be 1..10000 metres");
    }
    writable(terrain);
    auto& data = *terrain.data;
    const float ratio = size / data.size;
    for (auto& instance : data.grass) {
        instance.x *= ratio;
        instance.z *= ratio;
    }
    for (auto& instance : data.trees) {
        instance.x *= ratio;
        instance.z *= ratio;
    }
    auto corners = data.corners;
    for (auto& corner : corners) {
        corner.x *= ratio;
        corner.z *= ratio;
    }
    data.size = size;
    if (!validCornerOffsets(data, corners)) {
        float low = 0.f, high = 1.f;
        for (int i = 0; i < 20; ++i) {
            const float t = (low + high) * .5f;
            auto candidate = corners;
            for (int corner = 0; corner < 4; ++corner) {
                candidate[corner].x *= t;
                candidate[corner].z *= t;
            }
            if (validCornerOffsets(data, candidate)) low = t;
            else high = t;
        }
        for (auto& corner : corners) {
            corner.x *= low;
            corner.z *= low;
        }
    }
    data.corners = corners;
    data.lightmap.clear();
    data.lightmapLease = {};
    invalidate(data); // Rebuild render bounds, chunks and the terrain collision shape.
}
// Drag one footprint corner in the terrain's local XZ plane. Its displacement
// is interpolated along both adjacent boundaries, while the other corners stay
// fixed. Binary clamping stops a drag at the first non-folding footprint.
inline void moveCorner(Terrain& terrain, int corner, float x, float z) {
    if (corner < 0 || corner > 3 || !std::isfinite(x) || !std::isfinite(z) || !terrain.data) {
        return;
    }
    const auto& original = terrain.data->corners;
    const auto& current = original[corner];
    const CornerOffset desired{x, z};
    if (current.x == desired.x && current.z == desired.z) {
        return;
    }
    auto candidate = original;
    candidate[corner] = desired;
    if (!validCornerOffsets(*terrain.data, candidate)) {
        // Preserve the last valid shape while still allowing a long drag to stop
        // naturally at the first non-folding boundary.
        float low = 0.f, high = 1.f;
        for (int i = 0; i < 20; ++i) {
            const float t = (low + high) * .5f;
            candidate[corner] = {current.x + (desired.x - current.x) * t,
                                 current.z + (desired.z - current.z) * t};
            if (validCornerOffsets(*terrain.data, candidate)) {
                low = t;
            } else {
                high = t;
            }
        }
        if (low <= 1e-5f) {
            return;
        }
        candidate[corner] = {current.x + (desired.x - current.x) * low,
                             current.z + (desired.z - current.z) * low};
    }
    writable(terrain);
    auto& d = *terrain.data;
    d.corners = candidate;
    for (auto* instances : {&d.grass, &d.trees}) {
        instances->erase(std::remove_if(instances->begin(),
                                        instances->end(),
                                        [&](const auto& f) { return !contains(d, f.x, f.z); }),
                         instances->end());
    }
    d.lightmap.clear();
    d.lightmapLease = {};
    invalidate(d);
}

// Compatibility helper for old edge-drag tooling. New editor handles use
// moveCorner(); moving an entire side applies the same legacy displacement to
// both endpoint corners.
inline void moveEdge(Terrain& terrain, int side, float outward) {
    if (side < 0 || side > 3 || !std::isfinite(outward) || !terrain.data) {
        return;
    }
    auto corners = terrain.data->corners;
    if (side == 0) {
        corners[0].z = corners[1].z = -outward;
    } else if (side == 1) {
        corners[1].x = corners[2].x = outward;
    } else if (side == 2) {
        corners[2].z = corners[3].z = outward;
    } else {
        corners[0].x = corners[3].x = -outward;
    }
    for (auto& corner : corners) {
        corner.x = std::clamp(corner.x, -terrain.data->size, 10000.f - terrain.data->size);
        corner.z = std::clamp(corner.z, -terrain.data->size, 10000.f - terrain.data->size);
    }
    if (!validCornerOffsets(*terrain.data, corners)) {
        return;
    }
    writable(terrain);
    auto& d = *terrain.data;
    d.corners = corners;
    for (auto* instances : {&d.grass, &d.trees}) {
        instances->erase(std::remove_if(instances->begin(),
                                        instances->end(),
                                        [&](const auto& f) { return !contains(d, f.x, f.z); }),
                         instances->end());
    }
    d.lightmap.clear();
    d.lightmapLease = {};
    invalidate(d);
}
inline bool intersect(const Data& d, Vec3 origin, Vec3 direction, Vec3& hit) {
    float nearest = std::numeric_limits<float>::infinity();
    auto triangle = [&](Vec3 a, Vec3 b, Vec3 c, float minT, float maxT, float& t) {
        const Vec3 e1 = b - a, e2 = c - a, p = cross(direction, e2);
        const float determinant = dot(e1, p);
        if (std::abs(determinant) < 1e-8f) {
            return false;
        }
        const float inverse = 1.f / determinant;
        const Vec3 delta = origin - a;
        const float u = dot(delta, p) * inverse;
        if (u < 0 || u > 1) {
            return false;
        }
        const Vec3 q = cross(delta, e1);
        const float v = dot(direction, q) * inverse;
        if (v < 0 || u + v > 1) {
            return false;
        }
        t = dot(e2, q) * inverse;
        return t >= minT - 1e-4f && t <= maxT + 1e-4f;
    };
    auto testCell = [&](int x, int z, float minT, float maxT) {
        const auto a = point(d, x, z), b = point(d, x + 1, z),
                   c = point(d, x, z + 1), e = point(d, x + 1, z + 1);
        float t = 0;
        if (triangle(a, c, b, minT, std::min(maxT, nearest), t)) {
            nearest = std::min(nearest, t);
        }
        if (triangle(b, c, e, minT, std::min(maxT, nearest), t)) {
            nearest = std::min(nearest, t);
        }
    };
    const int last = d.resolution - 1;
    // Corner offsets warp only the outer grid row and column. Visit those
    // perimeter cells directly, then use grid DDA for the unchanged interior.
    for (int x = 0; x < last; ++x) {
        testCell(x, 0, 0.f, nearest);
        testCell(x, last - 1, 0.f, nearest);
    }
    for (int z = 1; z < last - 1; ++z) {
        testCell(0, z, 0.f, nearest);
        testCell(last - 1, z, 0.f, nearest);
    }

    const float cell = d.size / last;
    float entry = 0.f, exit = nearest;
    for (int axis : {0, 2}) {
        const float o = axis == 0 ? origin.x : origin.z;
        const float v = axis == 0 ? direction.x : direction.z;
        const float lo = cell, hi = d.size - cell;
        if (std::abs(v) < 1e-9f) {
            if (o < lo || o > hi) {
                if (nearest < std::numeric_limits<float>::infinity()) {
                    hit = origin + direction * nearest;
                    return true;
                }
                return false;
            }
        } else {
            float a = (lo - o) / v, b = (hi - o) / v;
            if (a > b) std::swap(a, b);
            entry = std::max(entry, a);
            exit = std::min(exit, b);
        }
    }
    if (entry <= exit) {
        const Vec3 start = origin + direction * (entry + 1e-5f);
        int x = std::clamp(int(std::floor(start.x / cell)), 1, last - 2);
        int z = std::clamp(int(std::floor(start.z / cell)), 1, last - 2);
        const int sx = direction.x >= 0 ? 1 : -1, sz = direction.z >= 0 ? 1 : -1;
        const float infinity = std::numeric_limits<float>::infinity();
        auto next = [&](int index, float o, float v, int step) {
            if (std::abs(v) < 1e-9f) return infinity;
            const float boundary = (index + (step > 0 ? 1 : 0)) * cell;
            return (boundary - o) / v;
        };
        float tx = next(x, origin.x, direction.x, sx), tz = next(z, origin.z, direction.z, sz);
        for (int i = 0; i < last * 2 + 4 && x >= 1 && z >= 1 && x <= last - 2 && z <= last - 2;
             ++i) {
            testCell(x, z, entry, std::min(exit, nearest));
            if (std::min(tx, tz) > exit || std::min(tx, tz) >= nearest) break;
            const bool advanceX = tx <= tz, advanceZ = tz <= tx;
            if (advanceX) {
                x += sx;
                tx = next(x, origin.x, direction.x, sx);
            }
            if (advanceZ) {
                z += sz;
                tz = next(z, origin.z, direction.z, sz);
            }
        }
    }
    if (!std::isfinite(nearest)) {
        return false;
    }
    hit = origin + direction * nearest;
    return true;
}
struct SurfaceTriangle {
    std::array<int, 3> indices{};
    std::array<float, 3> weights{};
};
inline bool surfaceTriangle(const Data& d, float x, float z, SurfaceTriangle& result) {
    if (d.resolution < 2 || !contains(d, x, z)) {
        return false;
    }
    const int last = d.resolution - 1;
    const float cell = d.size / last;
    const Vec3 query{x, 0, z};
    auto triangle = [&](Vec3 a, Vec3 b, Vec3 c, int ia, int ib, int ic) {
        float wa = 0, wb = 0, wc = 0;
        if (!barycentricXZ(query, a, b, c, wa, wb, wc)) {
            return false;
        }
        const std::array<float, 3> weights{
            std::max(0.f, wa), std::max(0.f, wb), std::max(0.f, wc)};
        const float sum = weights[0] + weights[1] + weights[2];
        if (sum <= 1e-8f) {
            return false;
        }
        result.indices = {ia, ib, ic};
        result.weights = {weights[0] / sum, weights[1] / sum, weights[2] / sum};
        return true;
    };
    auto sampleCell = [&](int ix, int iz) {
        const auto a = point(d, ix, iz), b = point(d, ix + 1, iz), c = point(d, ix, iz + 1),
                   e = point(d, ix + 1, iz + 1);
        const int ia = iz * d.resolution + ix, ib = ia + 1, ic = ia + d.resolution,
                  ie = ic + 1;
        return triangle(a, c, b, ia, ic, ib) || triangle(b, c, e, ib, ic, ie);
    };
    // Match intersect(): test the warped perimeter strips before the regular
    // interior, so a hit on a stretched corner maps to that same surface cell.
    for (int ix = 0; ix < last; ++ix) {
        for (int iz : {0, last - 1}) {
            if (sampleCell(ix, iz)) {
                return true;
            }
        }
    }
    for (int iz = 1; iz < last - 1; ++iz) {
        for (int ix : {0, last - 1}) {
            if (sampleCell(ix, iz)) {
                return true;
            }
        }
    }
    if (last <= 2 || x < cell || x > d.size - cell || z < cell || z > d.size - cell) {
        return false;
    }
    const int ix = std::clamp(int(x / cell), 1, last - 2);
    const int iz = std::clamp(int(z / cell), 1, last - 2);
    return sampleCell(ix, iz);
}
inline int nearestSurfaceSample(const Data& d, float x, float z) {
    SurfaceTriangle surface;
    if (!surfaceTriangle(d, x, z, surface)) {
        return -1;
    }
    int result = -1;
    float distanceSquared = std::numeric_limits<float>::infinity();
    for (int i = 0; i < 3; ++i) {
        if (surface.weights[i] <= 1e-5f) {
            continue;
        }
        const auto sample =
            point(d, surface.indices[i] % d.resolution, surface.indices[i] / d.resolution);
        const float dx = sample.x - x, dz = sample.z - z;
        const float candidate = dx * dx + dz * dz;
        if (candidate < distanceSquared) {
            distanceSquared = candidate;
            result = surface.indices[i];
        }
    }
    return result;
}
inline void brush(Terrain& terrain,
                  Vec3 center,
                  int tool,
                  float radius,
                  float strength,
                  float falloff,
                  float height,
                  int layer,
                  float dt,
                  int shape = 0) {
    if (!terrain.data || !std::isfinite(radius) || radius <= 1e-6f ||
        !std::isfinite(center.x) || !std::isfinite(center.z)) {
        return;
    }
    writable(terrain);
    auto& d = *terrain.data;
    const int n = d.resolution;
    PayloadVector<float> original;
    if (tool == 2) {
        original = d.heights;
    }
    SurfaceTriangle hitTriangle;
    const bool hasHitTriangle =
        tool < 2 && surfaceTriangle(d, center.x, center.z, hitTriangle);
    std::array<float, 3> hitTriangleHeights{};
    if (hasHitTriangle) {
        for (int i = 0; i < 3; ++i) {
            hitTriangleHeights[i] = d.heights[hitTriangle.indices[i]];
        }
    }
    bool changed = false;
    int minX = n, minZ = n, maxX = -1, maxZ = -1, nearestIndex = -1;
    float nearestDistanceSquared = std::numeric_limits<float>::infinity();
    auto noteChanged = [&](int x, int z) {
        changed = true;
        minX = std::min(minX, x);
        minZ = std::min(minZ, z);
        maxX = std::max(maxX, x);
        maxZ = std::max(maxZ, z);
    };
    auto applySample = [&](int x, int z, float weight) {
        const float amount = strength * dt * weight;
        const int i = z * n + x;
        bool sampleChanged = false;
        if (tool == 4) {
            const auto old = d.weights[i];
            for (int k = 0; k < 4; ++k) {
                d.weights[i][k] +=
                    ((k == layer ? 1.f : 0.f) - d.weights[i][k]) * std::clamp(amount, 0.f, 1.f);
            }
            sampleChanged = old != d.weights[i];
        } else {
            const float old = d.heights[i];
            float value = old;
            if (tool < 2) {
                value += amount * (tool == 0 ? 1 : -1);
            } else if (tool == 3) {
                value += (height - old) * std::clamp(amount, 0.f, 1.f);
            } else {
                float sum = 0;
                for (int rz = std::max(0, z - 1); rz <= std::min(n - 1, z + 1); ++rz) {
                    for (int rx = std::max(0, x - 1); rx <= std::min(n - 1, x + 1); ++rx) {
                        sum += original[rz * n + rx];
                    }
                }
                const int count = (std::min(n - 1, z + 1) - std::max(0, z - 1) + 1) *
                                  (std::min(n - 1, x + 1) - std::max(0, x - 1) + 1);
                value += (sum / count - old) * std::clamp(amount, 0.f, 1.f);
            }
            d.heights[i] = std::clamp(value, -10000.f, 10000.f);
            sampleChanged = old != d.heights[i];
        }
        if (sampleChanged) {
            noteChanged(x, z);
        }
    };
    // Corner extensions can stretch the outer cells well beyond the unwarped
    // grid spacing. Scan mapped samples, and remember the closest one so a brush
    // centered in a stretched cell still edits its underlying terrain data.
    for (int z = 0; z < n; ++z) {
        for (int x = 0; x < n; ++x) {
            const auto sample = point(d, x, z);
            const float dx = sample.x - center.x, dz = sample.z - center.z;
            const float distanceSquared = dx * dx + dz * dz;
            if (distanceSquared < nearestDistanceSquared) {
                nearestDistanceSquared = distanceSquared;
                nearestIndex = z * n + x;
            }
            const float r2 = distanceSquared / (radius * radius);
            if (r2 > 1) {
                continue;
            }
            applySample(x, z, brushWeight(shape, dx / radius, dz / radius, falloff));
        }
    }
    if (hasHitTriangle) {
        // A coarse or stretched cell may have no vertex close enough to receive
        // the normal brush weight. Correct the hit triangle by the missing
        // interpolated delta so the terrain under the cursor still raises or
        // lowers gradually from its current height, without snapping to a base.
        float interpolatedDelta = 0;
        for (int i = 0; i < 3; ++i) {
            interpolatedDelta += hitTriangle.weights[i] *
                                 (d.heights[hitTriangle.indices[i]] - hitTriangleHeights[i]);
        }
        const float direction = tool == 0 ? 1.f : -1.f;
        const float targetDelta =
            direction * strength * dt * brushWeight(shape, 0.f, 0.f, falloff);
        const float correction = targetDelta - interpolatedDelta;
        if (direction * correction > 1e-6f) {
            for (const int index : hitTriangle.indices) {
                const float old = d.heights[index];
                d.heights[index] = std::clamp(old + correction, -10000.f, 10000.f);
                if (old != d.heights[index]) {
                    noteChanged(index % n, index / n);
                }
            }
        }
    }
    if (nearestIndex >= 0 && contains(d, center.x, center.z) && !hasHitTriangle) {
        // Non-height tools keep the fallback sample for stretched corner cells;
        // Raise and Lower use the full hit-triangle correction above instead.
        int fallbackIndex = nearestSurfaceSample(d, center.x, center.z);
        if (fallbackIndex < 0) {
            fallbackIndex = nearestIndex;
        }
        const auto sample = point(d, fallbackIndex % n, fallbackIndex / n);
        const float dx = sample.x - center.x, dz = sample.z - center.z;
        if (dx * dx + dz * dz > radius * radius) {
            const float weight = brushWeight(shape, 0, 0, falloff);
            if (weight > 0) {
                applySample(fallbackIndex % n, fallbackIndex / n, weight);
            }
        }
    }
    if (changed) {
        d.revision = nextRevision();
        if (tool != 4) {
            d.shapeRevision = d.revision;
        }
        const int count = chunkCount(d);
        for (int z = std::max(0, (minZ - 1) / chunkCells);
             z <= std::min(count - 1, (maxZ + 1) / chunkCells);
             ++z) {
            for (int x = std::max(0, (minX - 1) / chunkCells);
                 x <= std::min(count - 1, (maxX + 1) / chunkCells);
                 ++x) {
                d.chunks[z * count + x] = d.revision;
                if (tool != 4) {
                    d.heightChunks[z * count + x] = d.shapeRevision;
                }
            }
        }
    }
}
inline void importHeightmap(Terrain& terrain,
                            const AssetManager& assets,
                            const std::string& path,
                            float scale,
                            float offset) {
    auto file = assets.resolve(path);
    auto size = std::filesystem::file_size(file);
    if (!size || size > 64 * 1024 * 1024) {
        throw std::runtime_error("Heightmap exceeds 64MiB");
    }
    std::ifstream in(file, std::ios::binary);
    std::vector<unsigned char> bytes(size);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size))) {
        throw std::runtime_error("Cannot read heightmap");
    }
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(bytes.data(), int(size), &w, &h, &c) || w < 1 || h < 1 || w > 4096 ||
        h > 4096) {
        throw std::runtime_error("Heightmap requires at most 4096x4096 pixels");
    }
    bool high = stbi_is_16_bit_from_memory(bytes.data(), int(size));
    void* pixels =
        high ? static_cast<void*>(stbi_load_16_from_memory(bytes.data(), int(size), &w, &h, &c, 1))
             : static_cast<void*>(stbi_load_from_memory(bytes.data(), int(size), &w, &h, &c, 1));
    if (!pixels) {
        throw std::runtime_error("Cannot decode heightmap");
    }
    std::unique_ptr<void, decltype(&stbi_image_free)> cleanup(pixels, stbi_image_free);
    writable(terrain);
    auto& d = *terrain.data;
    for (int z = 0; z < d.resolution; ++z) {
        for (int x = 0; x < d.resolution; ++x) {
            float fx = float(x) * (w - 1) / (d.resolution - 1),
                  fz = float(z) * (h - 1) / (d.resolution - 1);
            int ix = int(fx), iz = int(fz);
            auto sample = [&](int a, int b) {
                return high ? static_cast<stbi_us*>(pixels)[b * w + a] / 65535.f
                            : static_cast<unsigned char*>(pixels)[b * w + a] / 255.f;
            };
            float a = fx - ix, b = fz - iz;
            float value =
                (sample(ix, iz) * (1 - a) + sample(std::min(ix + 1, w - 1), iz) * a) * (1 - b) +
                (sample(ix, std::min(iz + 1, h - 1)) * (1 - a) +
                 sample(std::min(ix + 1, w - 1), std::min(iz + 1, h - 1)) * a) *
                    b;
            d.heights[z * d.resolution + x] = std::clamp(offset + value * scale, -10000.f, 10000.f);
        }
    }
    invalidate(d);
}
} // namespace Terrains
