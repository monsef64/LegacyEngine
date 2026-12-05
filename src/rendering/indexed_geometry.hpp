#pragma once
#include "rendering/mesh.hpp"
#include <array>
#include <cstring>
#include <unordered_map>

struct IndexedGeometry {
    MeshOwnedArray<Vertex> vertices;
    MeshOwnedArray<std::uint32_t> indices;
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
    using LookupNode = std::pair<const Key, std::uint32_t>;
    std::unordered_map<Key,
                       std::uint32_t,
                       Hash,
                       std::equal_to<Key>,
                       LowMemory::TrackedAllocator<LookupNode, LowMemory::Tag::Meshes>>
        lookup;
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

// CPU-only preparation. Worker results retain this until owner-thread upload.
struct PreparedMeshUpload {
    IndexedGeometry indexed;
    Vec3 low{}, high{};
    float radius = 0;
    std::size_t gpuBytes(const MeshData& source) const noexcept {
        return indexed.indices.empty() ? source.vertices.size() * sizeof(Vertex)
                                       : indexed.vertices.size() * sizeof(Vertex) +
                                             indexed.indices.size() * sizeof(std::uint32_t);
    }
};
inline PreparedMeshUpload prepareMeshUpload(const MeshData& source, bool allowIndexing = true) {
    PreparedMeshUpload result;
    if (allowIndexing && source.topology == MeshData::Topology::Triangles &&
        source.vertices.size() >= 6) {
        result.indexed = indexGeometry(source);
        if (result.gpuBytes(source) >= source.vertices.size() * sizeof(Vertex)) {
            result.indexed = {};
        }
    }
    if (!source.vertices.empty()) {
        result.low = result.high = source.vertices.front().position;
    }
    for (const auto& vertex : source.vertices) {
        const auto p = vertex.position;
        result.low = {
            std::min(result.low.x, p.x), std::min(result.low.y, p.y), std::min(result.low.z, p.z)};
        result.high = {std::max(result.high.x, p.x),
                       std::max(result.high.y, p.y),
                       std::max(result.high.z, p.z)};
        result.radius = std::max(result.radius, std::sqrt(dot(p, p)));
    }
    return result;
}
