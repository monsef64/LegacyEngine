#pragma once
#include "animation/animation_clip.hpp"
#include "animation/animation_command_batch.hpp"
#include "animation/animator_system.hpp"
#include "core/resource_budget.hpp"
#include "core/streaming_budget.hpp"
#include "core/worker_pool.hpp"
#include "memory/pending_resource.hpp"
#include <array>
#include <map>

class AnimationSystem {
    enum class Phase { Stopped, Playing, Paused, Finished };
    struct Original {
        Entity target;
        std::string property;
        AnimationValue value{};
    };
    struct State {
        std::string asset;
        AnimationClip clip;
        std::vector<Original> originals, fadeValues, captureScratch;
        Phase phase = Phase::Stopped;
        bool loaded = false, recapture = false;
        float fadeTime = 0, fadeDuration = 0, sourceDuration = 1;
        bool sourceLoop = false;
    };
    std::map<std::pair<unsigned, unsigned>, State> states_;
    std::filesystem::path root_;
    SkeletonPose::Workspace freezeWorkspace_;
    // CPU I/O/decompression and clip decoding never run in the frame callback.
    std::map<std::string, LowMemory::PendingResource<AnimationClip>> pendingClips_;
    std::map<std::string, AnimationClip> clips_;
    std::size_t budgetBytes() const {
        std::size_t bytes =
            (freezeWorkspace_.target.capacity() + freezeWorkspace_.from.capacity()) *
                sizeof(ModelTRS) +
            freezeWorkspace_.affected.capacity();
        std::array<const SkeletonPose*, 64> skeletons{};
        std::size_t skeletonCount = 0;
        auto count = [&](const AnimationClip& clip) {
            bytes += sizeof(clip) + clip.model.capacity() +
                     clip.tracks.capacity() * sizeof(AnimationTrack);
            for (const auto& track : clip.tracks) {
                bytes += track.target.capacity() + track.property.capacity() +
                         track.keys.capacity() * sizeof(AnimationKey);
            }
            if (!clip.skeleton) {
                return;
            }
            const auto* pointer = clip.skeleton.get();
            for (std::size_t i = 0; i < skeletonCount; ++i) {
                if (skeletons[i] == pointer) {
                    return;
                }
            }
            if (skeletonCount < skeletons.size()) {
                skeletons[skeletonCount++] = pointer;
            } else {
                // More than 64 distinct skeletons: exact allocation-free fallback,
                // checking only clips preceding this one in the traversal order.
                bool reached = false, prior = false;
                auto inspect = [&](const AnimationClip& previous) {
                    if (&previous == &clip) {
                        reached = true;
                    } else if (!reached && previous.skeleton.get() == pointer) {
                        prior = true;
                    }
                };
                for (const auto& entry : clips_) {
                    inspect(entry.second);
                }
                for (const auto& entry : states_) {
                    inspect(entry.second.clip);
                }
                if (prior) {
                    return;
                }
            }
            bytes += clip.skeleton->storageBytes();
        };
        for (const auto& entry : clips_) {
            bytes += entry.first.capacity();
            count(entry.second);
        }
        for (const auto& entry : states_) {
            count(entry.second.clip);
            bytes += entry.second.asset.capacity() +
                     (entry.second.originals.capacity() + entry.second.fadeValues.capacity() +
                      entry.second.captureScratch.capacity()) *
                         sizeof(Original);
            for (const auto& value : entry.second.originals) {
                bytes += value.property.capacity();
            }
            for (const auto& value : entry.second.fadeValues) {
                bytes += value.property.capacity();
            }
            for (const auto& value : entry.second.captureScratch) {
                bytes += value.property.capacity();
            }
        }
        return bytes;
    }
    ResourceBudget::Usage trimBudget() {
        for (auto it = clips_.begin(); it != clips_.end(); ++it) {
            const bool active = std::any_of(states_.begin(), states_.end(), [&](const auto& entry) {
                return entry.second.loaded && entry.second.asset == it->first;
            });
            if (!active) {
                clips_.erase(it);
                break;
            }
        }
        return {budgetBytes(), 0};
    }
    ResourceBudget::Client budget_{"animation", [this] { return trimBudget(); }};
    void storeClip(const std::string& path, AnimationClip&& clip, bool streaming = true) {
        // State copies own any active property tracks; their typed skeleton
        // payloads remain shared even when an idle cached clip is removed.
        std::size_t incoming =
            sizeof(clip) + clip.model.capacity() + clip.tracks.capacity() * sizeof(AnimationTrack);
        for (const auto& track : clip.tracks) {
            incoming += track.target.capacity() + track.property.capacity() +
                        track.keys.capacity() * sizeof(AnimationKey);
        }
        if (clip.skeleton) {
            incoming += clip.skeleton->storageBytes();
        }
        std::optional<Streaming::Work> work;
        if (streaming) {
            work.emplace(incoming);
        }
        for (;;) {
            const auto before = budgetBytes();
            budget_.report({before, 0});
            try {
                budget_.admit({before + incoming, 0});
                break;
            } catch (const ResourceBudget::Deferred&) {
                throw;
            } catch (const std::runtime_error&) {
                if (budget_.reclaim().cpu >= before) {
                    throw;
                }
            }
        }
        clips_.insert_or_assign(path, std::move(clip));
        budget_.report({budgetBytes(), 0});
    }
    const AnimationClip* readyClip(const AssetManager& assets, const std::string& path) {
        // Cancelled/deleted owners need not request their completed jobs again.
        // Reap those futures so four abandoned loads cannot starve the queue.
        for (auto it = pendingClips_.begin(); it != pendingClips_.end();) {
            if (it->first != path &&
                it->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                try {
                    auto& loaded = it->second.get();
                    if (clips_.size() >= 64) {
                        clips_.erase(clips_.begin());
                    }
                    storeClip(it->first, std::move(loaded));
                } catch (const ResourceBudget::Deferred&) {
                    if (it->second.consumedWithoutResult()) {
                        it = pendingClips_.erase(it);
                    } else {
                        ++it;
                    }
                    continue; // retain publication deferral; retry failed worker decoding
                } catch (const std::exception&) {
                }
                it = pendingClips_.erase(it);
            } else {
                ++it;
            }
        }
        auto ready = clips_.find(path);
        if (ready != clips_.end()) {
            return &ready->second;
        }
        auto job = pendingClips_.find(path);
        if (job == pendingClips_.end()) {
            if (pendingClips_.size() >= 4) {
                return nullptr;
            }
            if (clips_.size() >= 64) {
                clips_.erase(clips_.begin());
            }
            auto future = WorkerPool::shared().submit(
                [assets, path] { return loadAnimationClip(assets, path); });
            if (future) {
                pendingClips_.emplace(path, std::move(*future));
            }
            return nullptr;
        }
        if (job->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return nullptr;
        }
        try {
            storeClip(path, std::move(job->second.get()));
        } catch (const ResourceBudget::Deferred&) {
            if (job->second.consumedWithoutResult()) {
                pendingClips_.erase(job);
            }
            return nullptr; // readyClip's caller retains the animation command
        } catch (...) {
            pendingClips_.erase(job);
            throw;
        }
        pendingClips_.erase(job);
        return &clips_.at(path);
    }

    static void restore(World& world, State& state) {
        for (const auto& o : state.originals) {
            if (const auto* p = animationProperty(o.property)) {
                writeAnimationValue(world, o.target, *p, o.value);
            }
        }
        updateHierarchy(world);
    }
    static void captureInto(World& world,
                            Entity owner,
                            const AnimationClip& clip,
                            std::vector<Original>& result) {
        result.resize(clip.tracks.size());
        std::size_t index = 0;
        for (const auto& track : clip.tracks) {
            auto target = animationTarget(world, owner, track.target);
            AnimationValue value{};
            if (!readAnimationValue(world, target, *animationProperty(track.property), value)) {
                throw std::runtime_error("Animation target/component missing: " + track.target +
                                         " / " + track.property);
            }
            auto& slot = result[index++];
            slot.target = target;
            slot.property = track.property;
            slot.value = value;
        }
    }
    static void remember(State& state, const std::vector<Original>& values) {
        for (const auto& v : values) {
            bool found = false;
            for (const auto& o : state.originals) {
                found |= o.target == v.target && o.property == v.property;
            }
            if (!found) {
                state.originals.push_back(v);
            }
        }
    }
    static void cancelFade(Animation& animation, State& state) {
        state.fadeDuration = 0;
        state.fadeTime = 0;
        state.fadeValues.clear();
        animation.blendWeight = 1;
        animation.blendFrozenPose.clear();
    }
    static void apply(World& world, Entity owner, Animation& animation, State& state) {
        applyAnimationClip(world, owner, state.clip, animation.time);
        if (state.fadeDuration <= 0) {
            return;
        }
        const float weight = animation.blendWeight;
        for (const auto& from : state.fadeValues) {
            const auto* property = animationProperty(from.property);
            AnimationValue to{};
            if (!readAnimationValue(world, from.target, *property, to)) {
                continue;
            }
            if (property->kind == AnimationValueKind::Quaternion) {
                auto q = nlerp(Quat{from.value[0], from.value[1], from.value[2], from.value[3]},
                               Quat{to[0], to[1], to[2], to[3]},
                               weight);
                to = {q.x, q.y, q.z, q.w};
            } else if (property->kind == AnimationValueKind::Boolean) {
                if (weight < .5f) {
                    to = from.value;
                }
            } else {
                for (int i = 0; i < property->lanes(); ++i) {
                    to[i] = from.value[i] + (to[i] - from.value[i]) * weight;
                }
            }
            writeAnimationValue(world, from.target, *property, to);
        }
        updateHierarchy(world);
    }

  public:
    struct Event {
        Entity owner;
        std::string_view name; // Engine-owned lifecycle literals; never caller text.
    };
    std::vector<Event> events;
    std::size_t memoryBytes() const {
        return budgetBytes();
    }
    void publishPreloaded(std::map<std::string, AnimationClip> clips,
                          const std::filesystem::path& assetRoot) {
        clips_.clear();
        budget_.report({budgetBytes(), 0});
        for (auto& entry : clips) {
            storeClip(entry.first,
                      std::move(entry.second),
                      false); // explicit bulk handoff, no per-clip frame gate
        }
        root_ = assetRoot;
    }
    void clear() {
        states_.clear();
        freezeWorkspace_ = {};
        pendingClips_.clear();
        clips_.clear();
        events.clear();
        root_.clear();
        budget_.report({});
    }
    void update(World& world, const AssetManager& assets, float seconds) {
        events.clear();
        if (root_ != assets.root) {
            freezeWorkspace_ = {};
            states_.clear();
            pendingClips_.clear();
            clips_.clear();
            root_ = assets.root;
        }
        budget_.report({budgetBytes(), 0});
        seconds = std::isfinite(seconds) ? std::clamp(seconds, 0.f, .25f) : 0;
        Animators::update(world, assets, seconds);
        world.each<Animation>([&](Entity owner, Animation& animation) {
            auto& state = states_[{owner.index, owner.generation}];
            if (!animation.started) {
                animation.started = true;
                if (animation.playOnStart && animation.commands.empty()) {
                    animation.request(AnimationAction::Play);
                }
            }
            if (state.asset != animation.clip) {
                if (state.loaded) {
                    restore(world, state);
                }
                state = State{};
                state.asset = animation.clip;
                animation.time = 0;
                animation.poseActive = false;
                animation.blendWeight = 1;
                animation.blendFrozenPose.clear();
            }
            AnimationCommandBatch batch(animation.commands);
            const auto& commands = batch.commands();
            bool began = false;
            auto emit = [&](const char* name) {
                const std::string_view n(name);
                int id = n == "onAnimationFinish"      ? 0
                         : n == "onAnimationRestarted" ? 1
                         : n == "onAnimationStopped"   ? 2
                         : n == "onAnimationStart"     ? 3
                         : n == "onAnimationPause"     ? 4
                                                       : 5;
                ++animation.eventSequence[id];
                events.push_back({owner, name});
            };
            for (std::size_t commandIndex = 0; commandIndex < commands.size(); ++commandIndex) {
                const auto& command = commands[commandIndex];
                try {
                    const bool changing = command.action == AnimationAction::CrossFade ||
                                          command.action == AnimationAction::PlayClip;
                    const AnimationClip* prepared = nullptr;
                    if (changing || (!state.loaded && command.action == AnimationAction::Play)) {
                        prepared = readyClip(assets, changing ? command.clip : animation.clip);
                        if (!prepared) {
                            batch.deferFrom(commandIndex);
                            break; // Keep the current pose playing while the worker loads the next
                                   // clip.
                        }
                    }
                    if (changing) {
                        const bool restarting = state.loaded && state.asset == command.clip;
                        auto next = *prepared;
                        if (!std::isfinite(command.duration) || command.duration < 0 ||
                            command.duration > 3600) {
                            throw std::runtime_error("Cross-fade duration must be 0..3600 seconds");
                        }
                        if (command.action == AnimationAction::CrossFade && state.loaded &&
                            state.clip.model != next.model) {
                            throw std::runtime_error(
                                "Cross-fade requires clips for the same model (or two property clips)");
                        }
                        captureInto(world, owner, next, state.captureScratch);
                        const auto& values = state.captureScratch;
                        const bool fading = command.action == AnimationAction::CrossFade &&
                                            state.loaded && animation.poseActive &&
                                            animation.blendWeight < 1;
                        const bool freeze = fading && !next.model.empty();
                        if (freeze) {
                            next.skeleton->blendLocalInto(
                                animation, freezeWorkspace_, freezeWorkspace_.target);
                        }
                        animation.blendSourceAnimation =
                            animation.poseActive ? animation.modelAnimation : -1;
                        animation.blendSourceTime = animation.time;
                        if (freeze) {
                            animation.blendFrozenPose.swap(freezeWorkspace_.target);
                        } else {
                            animation.blendFrozenPose.clear();
                        }
                        state.sourceDuration = state.loaded ? state.clip.duration : 1;
                        state.sourceLoop = animation.loop;
                        if (command.loop >= 0) {
                            animation.loop = command.loop != 0;
                        }
                        if (state.recapture) {
                            state.originals.clear();
                        }
                        remember(state, values);
                        state.fadeValues.swap(state.captureScratch);
                        state.fadeTime = 0;
                        state.fadeDuration = std::min(command.duration, next.duration);
                        animation.blendWeight = state.fadeDuration > 0 ? 0 : 1;
                        // Admission includes active state track copies, not only
                        // the shared clip cache. Skeleton bytes are conservative.
                        budget_.report({budgetBytes(), 0});
                        std::size_t nextBytes = next.tracks.capacity() * sizeof(AnimationTrack);
                        for (const auto& track : next.tracks) {
                            nextBytes += track.keys.capacity() * sizeof(AnimationKey) +
                                         track.target.capacity() + track.property.capacity();
                        }
                        budget_.admit({budgetBytes() + nextBytes, 0});
                        state.clip = std::move(next);
                        budget_.report({budgetBytes(), 0});
                        state.loaded = true;
                        state.recapture = false;
                        state.asset = animation.clip = command.clip;
                        state.phase = Phase::Playing;
                        animation.time = 0;
                        animation.error.clear();
                        apply(world, owner, animation, state);
                        emit("onAnimationStart");
                        if (restarting) {
                            emit("onAnimationRestarted");
                        }
                        began = true;
                        continue;
                    }
                    if (!state.loaded && command.action == AnimationAction::Play) {
                        auto clip = *prepared;
                        captureInto(world, owner, clip, state.captureScratch);
                        budget_.report({budgetBytes(), 0});
                        std::size_t clipBytes = clip.tracks.capacity() * sizeof(AnimationTrack);
                        for (const auto& track : clip.tracks) {
                            clipBytes += track.keys.capacity() * sizeof(AnimationKey) +
                                         track.target.capacity() + track.property.capacity();
                        }
                        budget_.admit({budgetBytes() + clipBytes, 0});
                        state.clip = std::move(clip);
                        budget_.report({budgetBytes(), 0});
                        state.originals.swap(state.captureScratch);
                        state.loaded = true;
                    }
                    switch (command.action) {
                    case AnimationAction::Play: {
                        const bool restarting = state.phase != Phase::Stopped;
                        if (state.recapture) {
                            captureInto(world, owner, state.clip, state.captureScratch);
                            state.originals.swap(state.captureScratch);
                            state.recapture = false;
                        }
                        cancelFade(animation, state);
                        state.phase = Phase::Playing;
                        animation.time = 0;
                        apply(world, owner, animation, state);
                        emit("onAnimationStart");
                        if (restarting) {
                            emit("onAnimationRestarted");
                        }
                        began = true;
                        break;
                    }
                    case AnimationAction::Pause:
                        if (state.phase == Phase::Playing) {
                            state.phase = Phase::Paused;
                            emit("onAnimationPause");
                        }
                        break;
                    case AnimationAction::Resume:
                        if (state.phase == Phase::Paused) {
                            state.phase = Phase::Playing;
                            emit("onAnimationResume");
                        }
                        break;
                    case AnimationAction::Stop: {
                        bool active = state.phase == Phase::Playing || state.phase == Phase::Paused;
                        cancelFade(animation, state);
                        state.phase = Phase::Stopped;
                        animation.time = 0;
                        if (state.loaded) {
                            apply(world, owner, animation, state);
                        }
                        if (active) {
                            emit("onAnimationStopped");
                        }
                        break;
                    }
                    case AnimationAction::Reset:
                        if (state.phase == Phase::Playing || state.phase == Phase::Paused) {
                            emit("onAnimationStopped");
                        }
                        cancelFade(animation, state);
                        state.phase = Phase::Stopped;
                        animation.time = 0;
                        restore(world, state);
                        animation.poseActive = false;
                        state.recapture = true;
                        break;
                    case AnimationAction::PlayClip:
                    case AnimationAction::CrossFade:
                        break;
                    }
                    animation.error.clear();
                } catch (const std::exception& e) {
                    animation.error = e.what();
                }
            }
            if (state.loaded && state.phase == Phase::Playing && !began) {
                animation.time += seconds;
                if (state.fadeDuration > 0) {
                    state.fadeTime += seconds;
                    animation.blendWeight = std::min(1.f, state.fadeTime / state.fadeDuration);
                    animation.blendSourceTime += seconds;
                    if (animation.blendSourceTime > state.sourceDuration) {
                        animation.blendSourceTime =
                            state.sourceLoop
                                ? std::fmod(animation.blendSourceTime, state.sourceDuration)
                                : state.sourceDuration;
                    }
                }
                if (animation.time >= state.clip.duration) {
                    if (animation.loop) {
                        emit("onAnimationRestarted");
                        animation.time = std::fmod(animation.time, state.clip.duration);
                    } else {
                        animation.time = state.clip.duration;
                        state.phase = Phase::Finished;
                        emit("onAnimationFinish");
                    }
                }
                apply(world, owner, animation, state);
                if (animation.blendWeight >= 1) {
                    cancelFade(animation, state);
                }
            }
            animation.duration = state.loaded ? state.clip.duration : 0;
            animation.isPlaying = state.phase == Phase::Playing;
            animation.paused = state.phase == Phase::Paused;
        });
        for (auto it = states_.begin(); it != states_.end();) {
            Entity owner{it->first.first, it->first.second};
            if (!world.alive(owner) || !world.has<Animation>(owner)) {
                it = states_.erase(it);
            } else {
                ++it;
            }
        }
        budget_.report({budgetBytes(), 0});
    }
};
