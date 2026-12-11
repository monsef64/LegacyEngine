#pragma once
#include "rendering/mesh.hpp"
#include "terrain/terrain.hpp"
namespace Terrains {
struct Vertex {
    Vec3 position, normal;
    std::array<float, 4> weights;
    std::array<float, 2> lightmapUV;
};
inline MeshOwnedArray<Vertex> chunk(const Data& d, int cx, int cz, int step) {
    MeshOwnedArray<Vertex> out;
    if (step <= 0 || step > chunkCells || chunkCells % step != 0) {
        throw std::invalid_argument("Invalid terrain chunk step");
    }
    const auto cells = std::size_t(chunkCells / step);
    out.reserve(cells * cells * 6);
    auto vertex = [&](int x, int z) {
        const float last = float(d.resolution - 1);
        return Vertex{point(d, x, z),
                      normal(d, x, z),
                      d.weights[z * d.resolution + x],
                      {x / last, z / last}};
    };
    auto tri = [&](Vertex a, Vertex b, Vertex c) {
        out.push_back(a);
        out.push_back(b);
        out.push_back(c);
    };
    const int x0 = cx * chunkCells, z0 = cz * chunkCells;
    for (int z = z0; z < z0 + chunkCells; z += step) {
        for (int x = x0; x < x0 + chunkCells; x += step) {
            auto a = vertex(x, z), b = vertex(x + step, z), c = vertex(x, z + step),
                 e = vertex(x + step, z + step);
            tri(a, c, b);
            tri(b, c, e);
        }
    }
    return out;
}
inline MeshOwnedArray<Vec3> collision(const Data& d) {
    MeshOwnedArray<Vec3> mesh;
    mesh.reserve(std::size_t(d.resolution - 1) * (d.resolution - 1) * 6);
    for (int z = 0; z < d.resolution - 1; ++z) {
        for (int x = 0; x < d.resolution - 1; ++x) {
            auto a = point(d, x, z), b = point(d, x + 1, z), c = point(d, x, z + 1),
                 e = point(d, x + 1, z + 1);
            for (auto p : {a, c, b, b, c, e}) {
                mesh.push_back(p);
            }
        }
    }
    return mesh;
}
} // namespace Terrains

namespace Terrains {
// Bake geometry uses the exact full-resolution surface, without render skirts.
inline MeshData bakeMesh(const Data& d) {
    MeshData mesh;
    mesh.vertices.reserve(std::size_t(d.resolution - 1) * (d.resolution - 1) * 6);
    for (int z = 0; z < d.resolution - 1; ++z) {
        for (int x = 0; x < d.resolution - 1; ++x) {
            const int dx[]{0, 0, 1, 1, 0, 1}, dz[]{0, 1, 0, 0, 1, 1};
            for (int k = 0; k < 6; ++k) {
                mesh.vertices.push_back(
                    {point(d, x + dx[k], z + dz[k]), normal(d, x + dx[k], z + dz[k])});
            }
        }
    }
    return mesh;
}
} // namespace Terrains
