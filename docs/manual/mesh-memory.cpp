// Manually invoked CPU mesh/skin ownership exercise; no GL context/test target.
#include "memory/pending_resource.hpp"
#include "models/mesh_simplify.hpp"
#include "rendering/gpu_skinning.hpp"
#include "rendering/indexed_geometry.hpp"
#include "terrain/terrain_mesh.hpp"
#include <cassert>
#include <future>
#include <iostream>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.usage(LowMemory::Tag::Meshes).current;
    const auto blocks = budget.usage(LowMemory::Tag::Meshes).blocks;
    {
        MeshData mesh;
        const Vertex a{{0, 0, 0}, {0, 1, 0}, 0, 0}, b{{1, 0, 0}, {0, 1, 0}, 1, 0},
            c{{0, 0, 1}, {0, 1, 0}, 0, 1};
        mesh.vertices = {a, b, c, a, b, c};
        auto indexed = indexGeometry(mesh);
        assert(indexed.vertices.size() == 3 && indexed.indices.size() == 6);
        const auto owned = mesh.vertices.capacity() * sizeof(Vertex) +
                           indexed.vertices.capacity() * sizeof(Vertex) +
                           indexed.indices.capacity() * sizeof(std::uint32_t);
        // Dedup hash nodes/buckets are gone; only result/source buffers remain.
        assert(budget.usage(LowMemory::Tag::Meshes).current == baseline + owned);
        {
            auto upload = prepareMeshUpload(mesh);
            assert(upload.indexed.indices.size() == 6 && upload.indexed.vertices.size() == 3);
            assert(upload.gpuBytes(mesh) == 3 * sizeof(Vertex) + 6 * sizeof(std::uint32_t));
            assert(upload.low.x == 0 && upload.high.x == 1 && upload.high.z == 1 &&
                   upload.radius == 1);
            auto animated = prepareMeshUpload(mesh, false);
            assert(animated.indexed.indices.empty() &&
                   animated.gpuBytes(mesh) == 6 * sizeof(Vertex));
        }
        auto copy = mesh;
        assert(copy.vertices.data() != mesh.vertices.data());
        const auto* backing = copy.vertices.data();
        auto moved = std::move(copy);
        assert(moved.vertices.data() == backing);
        bool rejected = false;
        const auto before = budget.usage(LowMemory::Tag::Meshes).current;
        try {
            moved.vertices.reserve(budget.usage(LowMemory::Tag::Meshes).limit / sizeof(Vertex) + 1);
        } catch (const std::bad_alloc&) {
            rejected = true;
        }
        assert(rejected && moved.vertices.data() == backing && moved.vertices.size() == 6);
        assert(budget.usage(LowMemory::Tag::Meshes).current == before);
    }
    assert(budget.usage(LowMemory::Tag::Meshes).current == baseline);
    Json part{{"bones", Json::array()},
              {"vertices",
               {{0, 0, 0, 0, 1, 0, 0, 0}, {1, 0, 0, 0, 1, 0, 1, 0}, {0, 0, 1, 0, 1, 0, 0, 1}}},
              {"weights", Json::array({Json::array(), Json::array(), Json::array()})}};
    {
        auto prepared = GpuSkinning::prepareSource(part);
        assert(prepared.data.size() == 3 && prepared.ranges.size() == 6 &&
               prepared.influences.size() == 6);
        const auto bytes = prepared.data.capacity() * sizeof(Vertex) +
                           prepared.ranges.capacity() * sizeof(unsigned) +
                           prepared.influences.capacity() * sizeof(float);
        assert(budget.usage(LowMemory::Tag::Meshes).current == baseline + bytes);
        std::promise<GpuSkinning::PreparedSource> promise;
        LowMemory::PendingResource<GpuSkinning::PreparedSource> pending(promise.get_future());
        const auto* backing = prepared.data.data();
        promise.set_value(std::move(prepared));
        for (int i = 0; i < 1000; ++i) {
            assert(pending.get().data.data() == backing);
            assert(budget.usage(LowMemory::Tag::Meshes).current == baseline + bytes);
        }
    }
    assert(budget.usage(LowMemory::Tag::Meshes).current == baseline);
    part["weights"][0] = Json::array({Json::array({0, 1})}); // bone 0 absent
    bool invalid = false;
    try {
        GpuSkinning::prepareSource(part);
    } catch (const std::runtime_error&) {
        invalid = true;
    }
    assert(invalid && budget.usage(LowMemory::Tag::Meshes).current == baseline);
    {
        Terrains::Data terrain;
        terrain.resolution = 17;
        auto chunk = Terrains::chunk(terrain, 0, 0, 1);
        assert(chunk.size() == 16 * 16 * 6);
        auto collision = Terrains::collision(terrain);
        auto bake = Terrains::bakeMesh(terrain);
        auto simplified = simplifyMeshTriangles(bake, 15);
        assert(collision.size() == chunk.size() && bake.vertices.size() == chunk.size());
        assert(simplified.size() == collision.size());
        for (std::size_t i = 0; i < collision.size(); ++i) {
            assert(collision[i].x == simplified[i].x && collision[i].z == simplified[i].z);
        }
        bool invalidStep = false;
        try {
            Terrains::chunk(terrain, 0, 0, 0);
        } catch (const std::invalid_argument&) {
            invalidStep = true;
        }
        assert(invalidStep);
    }
    assert(budget.usage(LowMemory::Tag::Meshes).current == baseline);
    assert(budget.usage(LowMemory::Tag::Meshes).blocks == blocks);
    std::cout
        << "MESH_MEMORY_OK vertex/index/hash ownership; copy/move; rejected growth preserves source; skin stream prevalidation/reservation; 1000 retained payload reads; clean tracking\n";
}
