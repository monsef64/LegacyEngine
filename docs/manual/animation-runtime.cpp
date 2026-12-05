// Manual display-free AnimationSystem update/restore lifecycle exercise.
#include "animation/animation_system.hpp"
#include <cassert>
#include <iostream>
int main() {
    Diagnostics::detailed = false;
    LowMemory::coreBudget().logger = nullptr;
    AssetManager assets;
    assets.root = ".cache/animation-runtime-fixtures";
    World world;
    const auto entity = world.create();
    Transform transform;
    transform.position = {5, 0, 0};
    world.add(entity, transform);
    Animation animation;
    animation.clip = "move.leanim";
    world.add(entity, animation);
    AnimationClip clip;
    clip.duration = 1;
    AnimationTrack track;
    track.property = "Transform.position";
    track.keys = {{0, {0, 0, 0, 0}}, {1, {8, 0, 0, 0}}};
    clip.tracks.push_back(std::move(track));
    std::map<std::string, AnimationClip> bank;
    bank.emplace("move.leanim", std::move(clip));
    AnimationSystem system;
    ResourceBudget::shared().beginFrame();
    system.publishPreloaded(std::move(bank), assets.root);
    for (int i = 0; i < 1000; ++i) {
        auto& state = world.get<Animation>(entity);
        state.request(AnimationAction::Play);
        system.update(world, assets, 0);
        assert(state.error.empty() && state.isPlaying);
        assert(world.get<Transform>(entity).position.x == 0);
        assert(!system.events.empty() && system.events.front().name == "onAnimationStart");
        system.update(world, assets, .25f);
        assert(world.get<Transform>(entity).position.x == 2);
        state.request(AnimationAction::Reset);
        system.update(world, assets, 0);
        assert(!state.isPlaying && world.get<Transform>(entity).position.x == 5);
    }
    world.destroy(entity);
    system.update(world, assets, 0);
    system.clear();
    assert(system.memoryBytes() == 0 && system.events.empty());
    std::cout
        << "ANIMATION_RUNTIME_OK 1000 real property Play/update/Reset recapture cycles; event names; entity removal; system clear (CPU-only)\n";
}
