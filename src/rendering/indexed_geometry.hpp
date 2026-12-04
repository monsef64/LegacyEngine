#pragma once
#include "rendering/mesh.hpp"
#include <array>
#include <cstring>
#include <unordered_map>

struct IndexedGeometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};
// Compare every attribute bit, not struct padding. Hard normals and UV seams
// remain split. First-use ordering preserves triangle order (incl. transparency).
inline IndexedGeometry indexGeometry(const MeshData& mesh) {
    using Key = std::array<std::uint32_t, 8>;
    struct Hash {
        std::size_t operator()(const Key& key) const {
            std::size_t hash = 2166136261u;
            for (auto word : key) {
                hash = (hash ^ word) * 16777619u;
            }
            return hash;
        }
    };
    std::unordered_map<Key, std::uint32_t, Hash> lookup;
    IndexedGeometry result;
    result.indices.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        const float attributes[]{vertex.position.x,
                                 vertex.position.y,
                                 vertex.position.z,
                                 vertex.normal.x,
                                 vertex.normal.y,
                                 vertex.normal.z,
                                 vertex.u,
                                 vertex.v};
        Key key;
        std::memcpy(key.data(), attributes, sizeof(attributes));
        const auto inserted = lookup.emplace(key, std::uint32_t(result.vertices.size()));
        if (inserted.second) {
            result.vertices.push_back(vertex);
        }
        result.indices.push_back(inserted.first->second);
    }
    return result;
}
