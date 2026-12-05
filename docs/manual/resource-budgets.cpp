// Display-free manual walkthrough: coordinator plus real audio cache eviction.
#include "audio/audio_system.hpp"
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include <iostream>
int main() {
    ResourceBudget::Coordinator c;
    c.limit = {100, 80};
    int audio = 0, texture = 0, models = 0;
    bool evictedAudio = false, evictedTexture = false;
    c.attach(&audio, "audio", [&] {
        evictedAudio = true;
        return ResourceBudget::Usage{};
    });
    c.attach(&texture, "textures", [&] {
        evictedTexture = true;
        return ResourceBudget::Usage{};
    });
    c.attach(&models, "active models", [] { return ResourceBudget::Usage{20, 30}; });
    c.report(&audio, {60, 0});
    c.report(&texture, {0, 50});
    c.report(&models, {20, 30});
    c.admit(&models, {80, 70});
    c.report(&models, {80, 70});
    if (!evictedAudio || !evictedTexture || c.total().cpu != 80 || c.total().gpu != 70) {
        return 1;
    }
    c.attach(&audio, "audio", {}); // Duplicate registration cannot reset usage.
    bool rejected = false;
    try {
        c.admit(&audio, {90, 0});
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    if (!rejected) {
        return 1;
    }
    c.detach(&models);
    if (c.total().cpu || c.total().gpu) {
        return 1;
    }
    auto& shared = ResourceBudget::shared();
    const auto original = shared.limit;
    shared.limit = {8 * 1024 * 1024, 8 * 1024 * 1024};
    {
        AudioSystem realAudio(true);
        std::map<std::string, std::vector<float>> clips;
        clips.emplace("idle.wav", std::vector<float>(1024 * 1024, 0.f));
        realAudio.publishPreloaded(std::move(clips), ".cache");
        if (realAudio.cachedClipCount() != 1) {
            return 1;
        }
        ResourceBudget::Client modelClient(
            "manual models", [] { return ResourceBudget::Usage{6 * 1024 * 1024, 0}; });
        modelClient.admit({6 * 1024 * 1024, 0});
        modelClient.report({6 * 1024 * 1024, 0});
        if (realAudio.cachedClipCount() != 0 || shared.total().cpu > shared.limit.cpu) {
            return 1;
        }
    }
    {
        AudioSystem activeAudio(true);
        std::map<std::string, std::vector<float>> clips;
        clips.emplace("active.wav", std::vector<float>(1024 * 1024, 0.f));
        activeAudio.publishPreloaded(std::move(clips), ".cache");
        World world;
        auto entity = world.create();
        world.add(entity, Transform{});
        AudioSource source;
        source.clip = "active.wav";
        source.play();
        world.add(entity, source);
        AssetManager assets;
        assets.root = ".cache";
        activeAudio.render(world, assets, 1);
        std::vector<float> scratch;
        scratch.reserve(4800);
        activeAudio.renderInto(world, assets, 2400, scratch);
        const auto* backing = scratch.data();
        const auto bytes = activeAudio.memoryBytes();
        for (int i = 0; i < 100; ++i) {
            activeAudio.renderInto(world, assets, 2400, scratch);
            if (scratch.data() != backing || activeAudio.memoryBytes() != bytes) {
                return 1;
            }
        }
        ResourceBudget::Client incoming("manual incoming", [] { return ResourceBudget::Usage{}; });
        bool protectedVoice = false;
        try {
            incoming.admit({6 * 1024 * 1024, 0});
        } catch (const std::runtime_error&) {
            protectedVoice = true;
        }
        if (!protectedVoice || activeAudio.cachedClipCount() != 1) {
            return 1;
        }
    }
    if (shared.total().cpu || shared.total().gpu) {
        return 1;
    }
    shared.limit = original;
    std::cout
        << "RESOURCE_BUDGET_OK CPU/GPU pressure; pinned rejection; real audio cache reclaimed by model admission; clients detached; 100 retained mixer blocks with stable backing/capacities\n";
}
