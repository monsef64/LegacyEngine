#pragma once
#include "animation/animation_system.hpp"
#include "animation/bone_attachment_system.hpp"
#include "audio/audio_system.hpp"
#include "core/components.hpp"
#include "core/profiler.hpp"
#include "editor/play_mode.hpp"
#include "effects/laser_update.hpp"
#include "gameplay/first_person.hpp"
#include "gameplay/raycast.hpp"
#include "gameplay/third_person.hpp"
#include "input/input.hpp"
#include "levels/level_system.hpp"
#include "particles/particle_update.hpp"
#include "physics/physics.hpp"
#include "physics/vehicle_visuals.hpp"
#include "project/project_io.hpp"
#include "scene/scene_camera.hpp"
#include "scripting/gameplay_host.hpp"
#include "scripting/luau_runtime.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// Native Play mode for the Qt editor. Scene ownership stays in the same World so
// editor/runtime bindings stay valid; Stop adopts the saved snapshot back. The
// host owns the frame clock, the gameplay cursor and the game-camera render.
class QtPlayMode {
  public:
    enum class State { Edit, Playing, Paused };
    State state() const {
        return !mode_.active() ? State::Edit : mode_.playing() ? State::Playing : State::Paused;
    }
    bool active() const {
        return mode_.active();
    }
    bool playing() const {
        return mode_.playing();
    }
    InputState& input() {
        return input_;
    }
    Physics& physics() {
        return physics_;
    }
    LuauRuntime& scripting() {
        return scripting_;
    }
    const AudioSystem& audio() const {
        return audio_;
    }
    const std::string& error() const {
        return error_;
    }
    // The Qt host implements cursor capture; scripts only receive the result.
    void setMouseLock(std::function<bool(bool)> callback) {
        mouseLock_ = std::move(callback);
    }
    void setLogger(std::function<void(const std::string&)> logger) {
        scripting_.setLogger(std::move(logger));
    }
    void configure(World& world,
                   const std::filesystem::path& assetRoot,
                   const ProjectIO::Meshes& meshes,
                   const std::filesystem::path& projectRoot) {
        // Script services capture this manager by reference; it must outlive them.
        assets_.root = assetRoot;
        levels_ = std::make_unique<LevelSystem>(meshes);
        levels_->setRoot(assets_.root);
        LevelSystem::active = levels_.get();
        configureScriptServices(
            scripting_, world, assets_, physics_, *levels_, meshes, [projectRoot] {
                return projectRoot.filename().string();
            });
        scripting_.setInputQuery(
            [this](const std::string& name, int phase) { return input_.button(name, phase); });
        scripting_.setMouseLock([this](bool locked) {
            if (locked && !input_.enabled) {
                return false;
            }
            return mouseLock_ ? mouseLock_(locked) : false;
        });
    }
    // The project can change after construction; keep the runtime roots in sync
    // so scripts, levels and physics resolve against the open project.
    void setAssetRoot(const std::filesystem::path& root) {
        assets_.root = root;
        if (levels_) {
            levels_->setRoot(root);
        }
        physics_.setAssetRoot(root);
    }
    bool start(World& world) {
        if (mode_.active() || !mode_.play(world)) {
            return false;
        }
        error_.clear();
        if (levels_) {
            // Stop withdraws the static pointer; the next Play session publishes
            // it again and starts without a stale request, failure or suspension.
            levels_->cancel();
            levels_->suspended = false;
            LevelSystem::active = levels_.get();
            editLevel_ = levels_->current();
        }
        input_.clear();
        input_.enabled = true;
        input_.mouseEnabled = true;
        physics_.reset();
        physics_.setAssetRoot(assets_.root);
        Particles::reset(world);
        try {
            scripting_.start(world, assets_);
        } catch (const std::exception& error) {
            error_ = error.what();
            scripting_.stop();
            input_.enabled = false;
            input_.mouseEnabled = false;
            mode_.stop(world);
            return false;
        }
        audio_.start(world);
        return true;
    }
    void pause() {
        if (!mode_.active()) {
            return;
        }
        mode_.pause();
        if (!mode_.playing() && mouseLock_) {
            mouseLock_(false);
        }
        input_.mouseLocked = mode_.playing() && input_.mouseLocked;
    }
    void stop(World& world) {
        if (!mode_.active()) {
            return;
        }
        if (levels_) {
            // Drop a transition that is still loading and refuse requests made
            // from stop callbacks while the runtime is being torn down.
            levels_->suspended = true;
            levels_->cancel();
        }
        scripting_.stop();
        audio_.clear();
        animations_.clear();
        physics_.reset();
        if (levels_) {
            // Play transitions are never persisted: the editor returns to the
            // level it started from, exactly like the scene snapshot.
            const auto& names = levels_->names();
            const bool known = !editLevel_.empty() &&
                               std::find(names.begin(), names.end(), editLevel_) != names.end();
            levels_->commit(known ? editLevel_ : std::string{}, false);
            levels_->suspended = false;
            LevelSystem::active = nullptr;
        }
        if (mouseLock_) {
            mouseLock_(false);
        }
        input_.mouseLocked = false;
        input_.clear();
        input_.enabled = false;
        input_.mouseEnabled = false;
        mode_.stop(world);
    }
    // Level transitions requested by scripts (loadLevel and friends) are
    // prepared off-thread. The host polls once per Play frame, hands a prepared
    // transition to enterLevel() and logs failures from takeLevelFailure().
    // `gate` runs on the host's GL thread to upload the level's GPU
    // dependencies; returning false defers publication to a later frame.
    void setLevelPreload(std::function<bool(LevelSystem::Transition&)> gate) {
        if (levels_) {
            levels_->preload = std::move(gate);
        }
    }
    std::optional<LevelSystem::Transition> pollLevel() {
        return levels_ ? levels_->poll() : std::nullopt;
    }
    std::optional<LevelSystem::Failure> takeLevelFailure() {
        if (!levels_) {
            return std::nullopt;
        }
        auto failure = levels_->takeFailure();
        if (failure && mode_.active()) {
            scripting_.postLevel(failure->name, failure->error, true);
        }
        return failure;
    }
    // Publishes a polled transition. The host has already moved
    // transition.level->world into `world`; the runtime systems restart for it.
    void enterLevel(World& world, LevelSystem::Transition& transition) {
        if (levels_) {
            levels_->suspended = true;
        }
        scripting_.stop();
        audio_.clear();
        animations_.clear();
        physics_.reset();
        if (levels_) {
            levels_->commit(transition.name, false);
            levels_->suspended = false;
        }
        try {
            scripting_.start(world, assets_);
            scripting_.postLevel(transition.name);
        } catch (const std::exception& error) {
            error_ = error.what();
        }
        audio_.start(world);
        if (!transition.name.empty()) {
            audio_.publishPreloaded(std::move(transition.audio), assets_.root);
            animations_.publishPreloaded(std::move(transition.clips), assets_.root);
        }
    }
    // Advances one rendered frame while Playing. Paused frames keep the scene
    // frozen; audio and particles only advance while Playing.
    void step(World& world, float seconds) {
        if (!mode_.playing()) {
            // Paused frames stay frozen, but accumulated mouse deltas must not
            // survive into the frame that resumes Play.
            input_.beginFrame();
            return;
        }
        seconds = std::clamp(seconds, 0.f, .25f);
        // Scopes only record while a profiler frame is open (see core/profiler.hpp).
        auto hierarchy = [&] {
            ProfileScope scope(ProfilePart::Hierarchy);
            updateHierarchy(world);
        };
        {
            ProfileScope scope(ProfilePart::Game);
            scripting_.update(seconds);
        }
        hierarchy();
        {
            ProfileScope scope(ProfilePart::Animation);
            animations_.update(world, assets_, seconds);
        }
        {
            ProfileScope scope(ProfilePart::Physics);
            physics_.setAssetRoot(assets_.root);
            physics_.update(world, seconds, [&](float dt) {
                input_.beginFixedInput();
                scripting_.fixedUpdate(dt);
                input_.endFixedInput();
                updateCharacterControllers(world, physics_);
                updateHierarchy(world);
                BoneAttachments::update(world, assets_);
                updateHierarchy(world);
            });
        }
        if (physics_.fault() != Physics::Fault::None) {
            // The native step finished but its contact batch was rejected.
            mode_.pause();
            if (mouseLock_) {
                mouseLock_(false);
            }
            input_.mouseLocked = false;
            error_ = std::string("Physics paused: ") + physics_.faultMessage() +
                     ". Stop Play, address the reported limit, then Play again.";
            return;
        }
        dispatchScriptContacts(scripting_, physics_);
        hierarchy();
        Vehicles::updateWheelMeshes(world, seconds);
        hierarchy();
        {
            ProfileScope scope(ProfilePart::Cameras);
            updateFPSCameras(world, seconds, input_);
            updateTPSCameras(world, physics_, seconds, input_);
            updateRecoil(world, seconds);
        }
        {
            ProfileScope scope(ProfilePart::Animation);
            BoneAttachments::update(world, assets_);
        }
        hierarchy();
        {
            ProfileScope scope(ProfilePart::Cameras);
            updateCameras(world, seconds);
        }
        hierarchy();
        {
            ProfileScope scope(ProfilePart::Audio);
            audio_.update(world, assets_, true);
        }
        world.each<AudioSource>([](Entity, AudioSource& source) { source.pendingEvents.clear(); });
        physics_.update(world, 0); // collider poses follow parent motion before picking
        Lasers::update(world, physics_);
        Particles::update(world,
                          std::min(seconds, .1f),
                          true,
                          false,
                          Entity{},
                          1.f,
                          [&](Entity emitter, const Ray& ray, float distance, RayHit& hit) {
                              return physics_.raycast(ray, distance, hit, [&](Entity other) {
                                  return other != emitter && isActive(world, other);
                              });
                          });
        // Gameplay events collected since the previous frame are consumed by
        // this frame; the next frame starts with cleared edges and deltas.
        input_.beginFrame();
    }

  private:
    PlayMode mode_;
    Physics physics_;
    LuauRuntime scripting_;
    AudioSystem audio_;
    AnimationSystem animations_;
    InputState input_;
    std::function<bool(bool)> mouseLock_;
    AssetManager assets_;
    std::unique_ptr<LevelSystem> levels_;
    std::string editLevel_;
    std::string error_;
};
