// Manual allocation/accounting exercise; no automated target.
#include "animation/animation_system.hpp"
#include "models/draw_pose_cache.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n) {
    ++allocations;
    if (auto* p = std::malloc(n ? n : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void* operator new(std::size_t n, std::align_val_t value) {
    ++allocations;
    const auto alignment = static_cast<std::size_t>(value);
    if (n > SIZE_MAX - (alignment - 1)) {
        throw std::bad_alloc();
    }
#ifdef _WIN32
    auto* p = _aligned_malloc(n ? n : 1, alignment);
#else
    auto* p = std::aligned_alloc(alignment, ((n ? n : 1) + alignment - 1) & ~(alignment - 1));
#endif
    if (p) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(n, alignment);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    ::operator delete(p, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept {
    ::operator delete(p, a);
}

int main() {
    Diagnostics::detailed = false;
    {
        World world;
        const auto entity = world.create();
        world.add(entity, Transform{});
        const auto* property = animationProperty("Transform.position");
        assert(property);
        AnimationValue value{};
        auto cycle = [&] {
            assert(writeAnimationValue(world, entity, *property, {1, 2, 3, 0}));
            assert(readAnimationValue(world, entity, *property, value));
            assert(value[0] == 1 && value[1] == 2 && value[2] == 3);
        };
        cycle();
        const auto before = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            cycle();
        }
        assert(allocations.load() == before);
        const auto parent = world.create();
        world.add(parent, Transform{});
        assert(setParent(world, entity, parent));
        world.get<Transform>(parent).position.x = 10;
        updateHierarchy(world);
        assert(world.get<Transform>(entity).position.x == 11);
        world.add(parent, Parent{parent, world.get<Transform>(parent)});
        updateHierarchy(world);
        assert(!world.has<Parent>(parent));
        world.destroy(parent);
        updateHierarchy(world);
        assert(!world.has<Parent>(entity));
    }

    {
        Animation animation;
        animation.request(AnimationAction::Pause);
        {
            AnimationCommandBatch batch(animation.commands);
            assert(batch.commands().size() == 1);
        }
        const auto capacity = animation.commands.capacity();
        const auto warm = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            animation.request(AnimationAction::Resume);
            AnimationCommandBatch batch(animation.commands);
            assert(batch.commands().front().action == AnimationAction::Resume);
        }
        assert(allocations.load() == warm && animation.commands.capacity() == capacity);
        animation.request(AnimationAction::Pause);
        animation.request(AnimationAction::Resume);
        {
            AnimationCommandBatch batch(animation.commands);
            batch.deferFrom(1);
        }
        assert(animation.commands.size() == 1 &&
               animation.commands[0].action == AnimationAction::Resume);
        {
            AnimationCommandBatch batch(animation.commands);
            animation.request(AnimationAction::Pause);
            batch.deferFrom(0);
        }
        assert(animation.commands.size() == 2 &&
               animation.commands[0].action == AnimationAction::Resume &&
               animation.commands[1].action == AnimationAction::Pause);
        animation.commands.clear();
        animation.request(AnimationAction::Resume);
        try {
            AnimationCommandBatch batch(animation.commands);
            throw 1;
        } catch (int) {
        }
        assert(animation.commands.empty() && animation.commands.capacity() >= capacity);
    }

    auto& tracked = LowMemory::coreBudget();
    tracked.logger = nullptr;
    const auto meshBlocks = tracked.usage(LowMemory::Tag::Meshes).blocks;
    const Json identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Json node{{"parent", -1},
              {"position", {0, 0, 0}},
              {"scale", {1, 1, 1}},
              {"rotation", {0, 0, 0, 1}},
              {"matrix", identity}};
    Json root{{"nodes", Json::array({node})}, {"animations", Json::array()}};
    {
        Json child = node;
        child["parent"] = 0;
        child["position"] = {0, 2, 0};
        child["matrix"][13] = 2;
        auto channel = [](int index, Json positions) {
            return Json{{"node", index},
                        {"positions", positions},
                        {"rotations", Json::array()},
                        {"scales", Json::array()}};
        };
        Json rig{
            {"nodes", Json::array({node, child})},
            {"animations",
             Json::array(
                 {Json{{"channels", Json::array({channel(0, {{0, 0, 0, 0}, {1, 4, 0, 0}})})}},
                  Json{{"channels", Json::array({channel(1, {{0, 0, 2, 0}, {1, 0, 6, 0}})})}}})}};
        auto skeleton = makeSkeletonPose(rig);
        Animation animation;
        animation.modelAnimation = 1;
        animation.time = 0.5f;
        animation.blendSourceAnimation = 0;
        animation.blendSourceTime = 0.5f;
        animation.blendWeight = 0.5f;
        SkeletonPose::Workspace workspace;
        std::vector<Mat4> matrices;
        skeleton->evaluateInto(animation, workspace, matrices);
        assert(std::abs(matrices[0].m[12] - 1) < 1e-6f);
        assert(std::abs(matrices[1].m[12] - 1) < 1e-6f && std::abs(matrices[1].m[13] - 3) < 1e-6f);
        SkeletonPose::Workspace freeze;
        auto interrupt = [&] {
            skeleton->blendLocalInto(animation, freeze, freeze.target);
            animation.blendFrozenPose.swap(freeze.target);
            skeleton->evaluateInto(animation, workspace, matrices);
        };
        interrupt();
        interrupt(); // warm both swapped buffers
        const auto before = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            interrupt();
        }
        assert(allocations.load() == before);
        // Repeated interruptions converge to the destination without losing hierarchy.
        assert(std::abs(matrices[1].m[13] - 4) < 1e-5f);
    }
    const auto baseline = tracked.current();
    std::map<std::string, AnimationClip> clips;
    {
        auto skeleton = makeSkeletonPose(root);
        Animation animation;
        animation.modelAnimation = -1;
        animation.blendSourceAnimation = -1;
        SkeletonPose::Workspace workspace;
        std::vector<Mat4> global;
        const auto expected = skeleton->evaluate(animation);
        animation.blendWeight = 0.5f;
        skeleton->evaluateInto(animation, workspace, global);
        const auto before = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            skeleton->evaluateInto(animation, workspace, global);
            assert(global.size() == expected.size());
            assert(!std::memcmp(global.data(), expected.data(), global.size() * sizeof(Mat4)));
        }
        assert(allocations.load() == before);
        {
            DrawPoseCache cache;
            std::vector<Animation> actors(260);
            for (auto& actor : actors) {
                actor.modelAnimation = -1;
            }
            auto draw = [&] {
                cache.beginDraw();
                for (auto& actor : actors) {
                    const auto& result = cache.evaluate(*skeleton, actor);
                    assert(result.size() == expected.size());
                    assert(
                        !std::memcmp(result.data(), expected.data(), result.size() * sizeof(Mat4)));
                }
            };
            draw(); // warm 256 cache slots plus overflow
            const auto bytes = cache.storageBytes();
            const auto warm = allocations.load();
            for (int i = 0; i < 1000; ++i) {
                draw();
            }
            assert(allocations.load() == warm && cache.storageBytes() == bytes);
            cache.clear();
            assert(cache.storageBytes() == 0);
        }
        animation.blendFrozenPose = skeleton->local(-1, 0);
        skeleton->evaluateInto(animation, workspace, global);
        const auto frozenBefore = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            skeleton->evaluateInto(animation, workspace, global);
        }
        assert(allocations.load() == frozenBefore);
        assert(!std::memcmp(global.data(), expected.data(), global.size() * sizeof(Mat4)));
    }
    std::vector<std::shared_ptr<const SkeletonPose>> skeletons;
    for (int i = 0; i < 70; ++i) {
        skeletons.push_back(makeSkeletonPose(root));
    }
    std::size_t expected = 0;
    for (int i = 0; i < 96; ++i) {
        AnimationClip clip;
        clip.skeleton = skeletons[i < 70 ? i : 65]; // exercises duplicate overflow fallback
        if (i % 2 == 0) {
            AnimationTrack track;
            track.keys.push_back(AnimationKey{0, {0, 0, 0, 0}});
            track.keys.push_back(AnimationKey{1, {1, 1, 1, 0}});
            clip.tracks.push_back(std::move(track));
        }
        auto [it, added] = clips.emplace("clip" + std::to_string(i), std::move(clip));
        assert(added);
        expected += it->first.capacity() + sizeof(AnimationClip) + it->second.model.capacity();
        expected += it->second.tracks.capacity() * sizeof(AnimationTrack);
        for (const auto& track : it->second.tracks) {
            expected += track.target.capacity() + track.property.capacity() +
                        track.keys.capacity() * sizeof(AnimationKey);
        }
    }
    for (const auto& skeleton : skeletons) {
        expected += skeleton->storageBytes();
    }
    auto& coordinator = ResourceBudget::shared();
    coordinator.beginFrame();
    const auto workBefore = Streaming::shared().stats().operations;
    {
        AnimationSystem system;
        system.publishPreloaded(std::move(clips), ".cache");
        assert(Streaming::shared().stats().operations ==
               workBefore); // bulk handoff must not consume 96 frame tickets
        assert(system.memoryBytes() == expected);
        const auto before = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            assert(system.memoryBytes() == expected);
        }
        assert(allocations.load() == before);
        system.clear();
        assert(system.memoryBytes() == 0);
    }
    assert(coordinator.total().cpu == 0 && coordinator.total().gpu == 0);
    assert(tracked.current() > baseline); // independent shared owners still retain arrays
    skeletons.clear();
    assert(tracked.current() == baseline);
    {
        std::weak_ptr<const SkeletonPose> weak;
        {
            auto shared = makeSkeletonPose(root);
            weak = shared;
            assert(tracked.current() > baseline);
        }
        assert(weak.expired());
        // allocate_shared control block remains live while a weak cache entry exists.
        assert(tracked.current() > baseline);
        weak.reset();
        assert(tracked.current() == baseline);
    }
    {
        ModelOwnedArray<int> values{1, 2, 3};
        const auto bytes = tracked.current();
        const auto* address = values.data();
        bool rejected = false;
        try {
            values.reserve(tracked.usage(LowMemory::Tag::Meshes).limit / sizeof(int) + 1);
        } catch (const std::bad_alloc&) {
            rejected = true;
        }
        assert(rejected && values.data() == address && values[2] == 3);
        assert(tracked.current() == bytes);
    }
    assert(tracked.current() == baseline);
    assert(tracked.usage(LowMemory::Tag::Meshes).blocks == meshBlocks);

    std::cout
        << "ANIMATION_ACCOUNTING_OK 1000 reports without global-new; 70 distinct/96 shared skeleton entries; exact overflow deduplication; bulk handoff preserves streaming allowance; shared/weak model owner lifetimes; rejected model-array growth preserves data; clear/detach tracking clean\n";
}
