// Geometry: what a mesh is made of, and builders for a few basic shapes.
//
// This is plain data in normal memory. Renderer::createMesh() copies it to the
// graphics card and returns the MeshHandle that a MeshRenderer component uses.

#pragma once

#include "core/math.hpp"
#include "memory/tracked_allocator.hpp"

#include <cstdint>
#include <vector>

struct Vertex {
    Vec3 position;
    Vec3 normal; // unit vector pointing away from the surface; lighting needs it
    float u = 0, v = 0;
};

template <class T>
using MeshOwnedArray = std::vector<T, LowMemory::TrackedAllocator<T, LowMemory::Tag::Meshes>>;

struct MeshData {
    enum class Topology {
        Triangles, // every three vertices form one triangle, and it is lit
        Lines,     // every two vertices form one line, drawn in a flat colour
    };

    Topology topology = Topology::Triangles;
    MeshOwnedArray<Vertex> vertices;
};

// Only the side of a triangle on which its vertices run counter-clockwise is
// drawn. That is the outside of the shapes below.

// A box centred on its own origin.
MeshData makeBox(Vec3 size);

// A flat rectangle facing up, centred on its own origin: `width` along X and
// `depth` along Z. It is not drawn when seen from below.
MeshData makePlane(float width, float depth);

// The lines of a square grid lying flat, centred on its own origin.
MeshData makeGrid(int cells, float cellSize);

// Refers to a mesh held by the Renderer. The default value is "no mesh".
struct MeshHandle {
    std::uint32_t id = UINT32_MAX;
    constexpr std::uint16_t index() const noexcept {
        return std::uint16_t(id);
    }
    constexpr std::uint16_t generation() const noexcept {
        return std::uint16_t(id >> 16);
    }
    explicit constexpr operator bool() const noexcept {
        return id != UINT32_MAX;
    }
    static constexpr MeshHandle make(std::uint16_t index, std::uint16_t generation) noexcept {
        return {std::uint32_t(generation) << 16 | index};
    }
};
static_assert(sizeof(MeshHandle) == 4, "Mesh handles must remain 32 bits");

// Round shapes centred at the origin. Capsule's cylindrical section runs along Y.
MeshData makeSphere(float radius);
MeshData makeCapsule(float radius, float height);

// Faceted cone, local Y axis, centred on origin. Shared geometry with its hull collider.
constexpr int kConeSegments = 32;
MeshData makeCone(float radius, float height);
inline std::vector<Vec3> coneHullVertices() {
    std::vector<Vec3> vertices{{0, 0.5f, 0}};
    for (int i = 0; i < kConeSegments; ++i) {
        const float a = 2 * kPi * i / kConeSegments;
        vertices.push_back({0.5f * std::cos(a), -0.5f, 0.5f * std::sin(a)});
    }
    return vertices;
}

// Slot metadata stays alive after GPU deletion. Exhausted generations retire;
// generation zero deliberately preserves the historic built-in primitive IDs.
struct MeshSlotIdentity {
    std::uint16_t generation = 0;
    bool retired = false;
    void invalidate() noexcept {
        if (generation == UINT16_MAX) {
            retired = true;
        } else {
            ++generation;
        }
    }
    bool matches(MeshHandle h, std::size_t index) const noexcept {
        return h && !retired && h.index() == index && h.generation() == generation;
    }
};
