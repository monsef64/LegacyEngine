// Manual material cache LRU/copy lifetime and tracked node walkthrough.
#include "core/components.hpp"
#include "materials/material_io.hpp"
#include "models/runtime_model.hpp"
#include <cassert>
#include <iostream>
#include <thread>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.usage(LowMemory::Tag::Materials).current;
    AssetManager assets;
    assets.root = ".cache/material-lru-manual";
    std::filesystem::create_directories(assets.root);
    {
        MaterialAssetCache cache;
        for (unsigned i = 0; i < 1025; ++i) {
            MaterialProperties p;
            p.color.x = float(i) / 2048;
            const auto path = std::to_string(i) + ".mat";
            saveMaterial(assets, path, p);
            assert(cache.get(assets, path).color.x == p.color.x);
        }
        auto saved = cache.get(assets, "0.mat");
        const auto steady = budget.usage(LowMemory::Tag::Materials).current;
        for (unsigned i = 0; i < 1025; ++i) {
            (void)cache.get(assets, std::to_string(i) + ".mat");
        }
        assert(budget.usage(LowMemory::Tag::Materials).current == steady);
        assert(saved.color.x == 0); // returned values outlive eviction
        assert(steady > baseline);
        cache.clear();
        assert(budget.usage(LowMemory::Tag::Materials).current == baseline);
    }
    {
        MaterialAssetCache cache;
        auto original = cache.acquire(assets, "0.mat");
        MaterialProperties changed = *original;
        changed.color.x = .75f;
        saveMaterial(assets, "0.mat", changed);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        auto latest = cache.acquire(assets, "0.mat");
        assert(original != latest && original->color.x == 0 && latest->color.x == .75f);
        World world;
        auto e = world.create();
        world.add(e, MeshRenderer{}).materialLease = latest;
        auto records = std::allocate_shared<ModelAssetOwnership>(
            LowMemory::TrackedAllocator<ModelAssetOwnership, LowMemory::Tag::Meshes>{});
        auto record = std::allocate_shared<const RuntimeModel>(
            LowMemory::TrackedAllocator<RuntimeModel, LowMemory::Tag::Meshes>{},
            Json{{"version", 1}, {"vertices", Json::array()}});
        records->records.emplace("model.glb", record);
        world.get<MeshRenderer>(e).modelLease = records;
        auto undo = world.snapshot();
        world.destroy(e);
        cache.clear();
        original.reset();
        latest.reset();
        records.reset();
        record.reset();
        world.restore(*undo);
        undo.reset();
        assert(world.get<MeshRenderer>(e).materialLease->color.x == .75f);
        assert(world.get<MeshRenderer>(e).modelLease->records.at("model.glb")->version == 1);
    }
    {
        MaterialAssetCache cache;
        std::vector<std::shared_ptr<const MaterialProperties>> consumers;
        for (unsigned i = 0; i < 1024; ++i) {
            consumers.push_back(cache.acquire(assets, std::to_string(i) + ".mat"));
        }
        bool pinned = false;
        try {
            (void)cache.acquire(assets, "1024.mat");
        } catch (const std::runtime_error&) {
            pinned = true;
        }
        assert(pinned);
        consumers[0].reset();
        assert(cache.acquire(assets, "1024.mat"));
    }
    assert(budget.usage(LowMemory::Tag::Materials).current == baseline);
    assert(budget.usage(LowMemory::Tag::Meshes).current == 0);
    std::cout
        << "MATERIAL_LRU_OK 1025 assets through 1024 slots; bounded tracked node storage; immutable hot-reload versions; pinned-set rejection; CPU model/material snapshot lifetime; clear returned tracking\n";
}
