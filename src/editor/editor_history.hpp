#pragma once
#include "animation/animator_controller.hpp"
#include "core/diagnostic_log.hpp"
#include "core/hierarchy.hpp"
#include "editor/selection.hpp"
#include "effects/camera_effects_io.hpp"
#include "effects/laser_io.hpp"
#include "effects/light_shafts_io.hpp"
#include "particles/particle_io.hpp"
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>

// Value-only signature: never compare struct padding or pointers into pools.
inline std::string sceneSignature(World& world,
                                  bool includeTransforms = true,
                                  const std::vector<Entity>* subset = nullptr) {
    std::string result;
    auto scalar = [&](auto value) {
        result.append(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    auto vec = [&](Vec3 v) {
        scalar(v.x);
        scalar(v.y);
        scalar(v.z);
    };
    auto transform = [&](const Transform& t) {
        vec(t.position);
        scalar(t.rotation.x);
        scalar(t.rotation.y);
        scalar(t.rotation.z);
        scalar(t.rotation.w);
        vec(t.scale);
        scalar(t.isStatic);
    };
    auto component = [&](Entity e, auto value, auto write) {
        using T = decltype(value);
        const auto* c = world.tryGet<T>(e);
        scalar(c != nullptr);
        if (c) {
            write(*c);
        }
    };

    for (Entity e : (subset ? *subset : world.entities())) {
        if (world.has<TerrainTreeMember>(e)) {
            continue;
        }
        scalar(e.index);
        scalar(e.generation);
        component(e, ParticleSystem{}, [&](const ParticleSystem& p) {
            scalar(p.loop);
            scalar(p.playOnAwake);
            scalar(p.localSpace);
            scalar(p.collision);
            scalar(p.useSpriteSheet);
            scalar(p.restitution);
            scalar(p.collisionFriction);
            scalar(p.duration);
            scalar(p.startDelay);
            scalar(p.rate);
            scalar(p.maxParticles);
            scalar(p.burstCount);
            scalar(p.shape);
            scalar(p.blend);
            scalar(p.sprite);
            scalar(p.lifetimeMin);
            scalar(p.lifetimeMax);
            scalar(p.speedMin);
            scalar(p.speedMax);
            scalar(p.sizeMin);
            scalar(p.sizeMax);
            scalar(p.endSize);
            scalar(p.alpha);
            scalar(p.endAlpha);
            scalar(p.radius);
            scalar(p.coneAngle);
            scalar(p.drag);
            scalar(p.rotationMin);
            scalar(p.rotationMax);
            scalar(p.angularVelocity);
            scalar(p.seed);
            scalar(p.sheetColumns);
            scalar(p.sheetRows);
            scalar(p.frameRate);
            vec(p.color);
            vec(p.endColor);
            vec(p.direction);
            vec(p.velocity);
            vec(p.gravity);
            vec(p.boxSize);
            scalar(p.texture.size());
            result += p.texture;
        });
        component(e, LuauScript{}, [&](const LuauScript& scripts) {
            scalar(scripts.additional.size());
            for (const auto* item : scriptSlots(scripts)) {
                const auto& script = *item;
                scalar(script.enabled);
                scalar(script.path.size());
                result += script.path;
                scalar(script.fields.size());
                for (const auto& [name, field] : script.fields) {
                    scalar(name.size());
                    result += name;
                    scalar(field.index());
                    std::visit(
                        [&](const auto& value) {
                            using T = std::decay_t<decltype(value)>;
                            if constexpr (std::is_same_v<T, std::string>) {
                                scalar(value.size());
                                result += value;
                            } else if constexpr (std::is_same_v<T, Vec3>) {
                                vec(value);
                            } else if constexpr (std::is_same_v<T, ScriptReference>) {
                                scalar(value.type.size());
                                result += value.type;
                                scalar(value.entity.index);
                                scalar(value.entity.generation);
                            } else {
                                scalar(value);
                            }
                        },
                        field);
                }
            }
        });
        component(e, GameplayUI{}, [&](const GameplayUI& ui) {
            scalar(ui.width);
            scalar(ui.height);
            scalar(ui.editor2D);
            scalar(ui.elements.size());
            for (const auto& element : ui.elements) {
                scalar(element.id);
                scalar(static_cast<std::uint8_t>(element.type));
                scalar(static_cast<std::uint8_t>(element.anchor));
                for (const auto* text : {&element.name, &element.text, &element.imagePath,
                                         &element.clickEvent, &element.changeEvent,
                                         &element.enterEvent, &element.leaveEvent}) {
                    scalar(text->size());
                    result += *text;
                }
                scalar(element.x);
                scalar(element.y);
                scalar(element.width);
                scalar(element.height);
                scalar(element.fontSize);
                for (const auto* color : {&element.color, &element.textColor}) {
                    scalar(color->r);
                    scalar(color->g);
                    scalar(color->b);
                    scalar(color->a);
                }
                scalar(element.visible);
                scalar(element.enabled);
                scalar(element.blocksInput);
                scalar(element.checked);
                scalar(element.value);
                scalar(element.minimum);
                scalar(element.maximum);
            }
        });
        component(e, Canvas{}, [&](const Canvas& canvas) {
            scalar(canvas.enabled);
            for (const auto* path : {&canvas.rml, &canvas.rcss}) {
                scalar(path->size());
                result += *path;
            }
        });
        component(e, ObjectTag{}, [&](const ObjectTag& t) {
            scalar(t.value.size());
            result += t.value;
        });
        component(e, ObjectActivity{}, [&](const ObjectActivity& a) { scalar(a.enabled); });
        component(e, Wind{}, [&](const Wind& wind) { result += Winds::settings(wind).dump(); });
        component(e, Timer{}, [&](const Timer& t) {
            scalar(t.duration);
            scalar(t.enabled);
            scalar(t.loop);
            scalar(t.autoStart);
        });
        component(e, PrefabMember{}, [&](const PrefabMember&) {});
        component(e, PrefabInstance{}, [&](const PrefabInstance& p) {
            scalar(p.asset.size());
            result += p.asset;
        });
        scalar(e.index);
        scalar(e.generation);
        component(e, ObjectName{}, [&](const ObjectName& n) {
            scalar(n.value.size());
            result += n.value;
        });

        component(e, Recoil{}, [&](const Recoil& c) { result += Recoils::settings(c).dump(); });
        component(e, Decal{}, [&](const Decal& d) { result += Decals::settings(d).dump(); });
        component(
            e, LightShafts{}, [&](const LightShafts& s) { result += Shafts::settings(s).dump(); });
        component(e, CloudSystem{}, [&](const CloudSystem& c) {
            result += Environment::settings(c).dump();
        });
        component(e, Water{}, [&](const Water& w) { result += Waters::settings(w).dump(); });
        component(e, BoneAttachment{}, [&](const BoneAttachment& b) {
            result += BoneAttachments::settings(b).dump();
            scalar(b.source.index);
            scalar(b.source.generation);
        });
        component(e, Vehicle{}, [&](const Vehicle& v) { result += Vehicles::settings(v).dump(); });
        component(e, River{}, [&](const River& c) { result += Environment::settings(c).dump(); });
        component(e, Fog{}, [&](const Fog& f) { result += Fogs::settings(f).dump(); });
        component(e, CameraEffects{}, [&](const CameraEffects& c) {
            for (const auto& f : CameraFx::boolFields) {
                scalar(c.*f.member);
            }
            for (const auto& f : CameraFx::floatFields) {
                scalar(c.*f.member);
            }
        });
        scalar(world.has<Terrain>(e));
        if (const auto* terrain = world.tryGet<Terrain>(e)) {
            const auto& t = *terrain;
            scalar(t.asset.size());
            result += t.asset;
            scalar(bool(t.data));
            if (t.data) {
                scalar(t.data->revision);
            }
        }
        component(e, Laser{}, [&](const Laser& l) { result += Lasers::settings(l).dump(); });
        auto light = [&](const LightSettings& l) {
            vec(l.color);
            scalar(l.intensity);
            scalar(l.enabled);
            scalar(l.shadows);
            scalar(l.range);
            scalar(l.innerAngle);
            scalar(l.outerAngle);
            scalar(l.shadowDistance);
            scalar(l.shadowBias);
            scalar(l.mode);
            scalar(l.softness);
            scalar(l.lodEnabled);
            scalar(l.lodDistance);
            scalar(l.lodShadowDistance);
            scalar(l.bake.size());
            result += l.bake;
            scalar(l.shadowQuality);
            scalar(l.cookie.size());
            result += l.cookie;
        };
        component(e, DirectionalLight{}, light);
        component(e, PointLight{}, light);
        component(e, SpotLight{}, light);
        component(e, CharacterController{}, [&](const CharacterController& c) {
            scalar(c.speed);
            scalar(c.sprintMultiplier);
            scalar(c.jumpSpeed);
            scalar(c.groundProbe);
            scalar(c.canMove);
            scalar(c.canJump);
            scalar(c.canSprint);
        });
        component(e, NavMeshObstacle{}, [&](const NavMeshObstacle& o) {
            result += Navigation::obstacleSettings(o).dump();
        });
        component(e, NavMeshAgent{}, [&](const NavMeshAgent& a) {
            result += Navigation::agentSettings(a).dump();
        });
        component(e, TPSCamera{}, [&](const TPSCamera& c) {
            result += TPSCameras::settings(c).dump();
            scalar(c.target.index);
            scalar(c.target.generation);
        });
        component(e, FPSCamera{}, [&](const FPSCamera& f) {
            scalar(f.isFreecam);
            scalar(f.mouseLook);
            scalar(f.speed);
            scalar(f.sensitivity);
        });
        component(e, Skybox{}, [&](const Skybox& sky) {
            scalar(sky.cubemap.size());
            result += sky.cubemap;
            scalar(sky.type);
            vec(sky.color);
            scalar(sky.enabled);
            scalar(sky.affectEnvironment);
            scalar(sky.environmentIntensity);
            for (const auto* p :
                 {&sky.right, &sky.left, &sky.top, &sky.bottom, &sky.front, &sky.back, &sky.hdr}) {
                scalar(p->size());
                result += *p;
            }
        });
        component(
            e, AudioListener{}, [&](const AudioListener& listener) { scalar(listener.enabled); });
        component(e, AudioSource{}, [&](const AudioSource& a) {
            scalar(a.clip.size());
            result += a.clip;
            scalar(a.volume);
            scalar(a.pitch);
            scalar(a.pan);
            scalar(a.distance);
            scalar(a.blend);
            scalar(a.looping);
            scalar(a.muted);
            scalar(a.playOnStart);
        });
        component(e, Camera{}, [&](const Camera& c) {
            scalar(c.active);
            scalar(c.orthographic);
            scalar(c.fieldOfView);
            scalar(c.nearClip);
            scalar(c.farClip);
            scalar(c.orthographicSize);
            scalar(c.viewportX);
            scalar(c.viewportY);
            scalar(c.viewportWidth);
            scalar(c.viewportHeight);
            scalar(c.targetEntity.index);
            scalar(c.targetEntity.generation);
            vec(c.target);
            vec(c.followOffset);
            scalar(c.tracking);
            scalar(c.following);
        });
        component(e, ObjectLayer{}, [&](const ObjectLayer& layer) { scalar(layer.value); });
        component(e, InspectorOrder{}, [&](const InspectorOrder& order) {
            scalar(order.types.size());
            for (int id : order.types) {
                scalar(id);
            }
        });
        component(
            e, Animator{}, [&](const Animator& a) { result += Animators::settings(a).dump(); });
        component(e, Animation{}, [&](const Animation& a) {
            scalar(a.clip.size());
            result += a.clip;
            scalar(a.loop);
            scalar(a.playOnStart);
        });
        component(e, Raycast{}, [&](const Raycast& q) {
            scalar(q.type);
            scalar(q.distance);
            scalar(q.radius);
            scalar(q.angle);
            scalar(q.samples);
            vec(q.offset);
            scalar(q.layerMask);
            scalar(q.includeTriggers);
        });
        component(e, Transform{}, [&](const Transform& t) {
            if (includeTransforms) {
                transform(t);
            }
        });
        component(e, MeshRenderer{}, [&](const MeshRenderer& m) {
            if (m.model.empty()) {
                scalar(m.mesh.id);
            }
            scalar(m.model.size());
            result += m.model;
            scalar(m.lightmap.size());
            result += m.lightmap;
            scalar(m.lightmapGrid);
            vec(m.color);
            scalar(m.checkerboard);
            scalar(m.castShadow);
            scalar(m.specular);
            scalar(m.material.size());
            result += m.material;
            scalar(m.materialOverrides);
            const auto& p = m.materialValues;
            scalar(p.shader);
            vec(p.color);
            scalar(p.texture.size());
            result += p.texture;
            scalar(p.normalMap.size());
            result += p.normalMap;
            scalar(p.normalStrength);
            scalar(p.tilingX);
            scalar(p.tilingY);
            scalar(p.specular);
        });
        component(e, Collider{}, [&](const Collider& c) {
            vec(c.size);
            vec(c.center);
            scalar(c.friction);
            scalar(c.bounciness);
            scalar(c.shape);
            scalar(c.radius);
            scalar(c.height);
            scalar(c.isTrigger);
            scalar(c.meshDetail);
            scalar(c.model.size());
            result += c.model;
        });
        component(e, RigidBody{}, [&](const RigidBody& b) {
            scalar(b.mass);
            scalar(b.useGravity);
            scalar(b.floatOnRivers);
            vec(b.linearVelocity);
            vec(b.angularVelocity);
            scalar(b.drag);
            scalar(b.angularDrag);
            scalar(b.isKinematic);
        });
        component(e, Parent{}, [&](const Parent& p) {
            scalar(p.entity.index);
            scalar(p.entity.generation);
            transform(p.previous);
        });
    }
    return result;
}

class EditorHistory {
  public:
    explicit EditorHistory(World& world, Entity selection = {}) {
        baseline_ = capture(world, selection);
    }
    // Call after scene UI, but only in Edit mode. Active gestures are committed
    // together when the pointer/text widget is released, not once per frame.
    void observe(World& world, Entity selection, bool gestureActive) {
        if (!gestureActive) {
            commit(world, selection);
        }
    }
    std::size_t storageBytes() const {
        std::size_t bytes = 0;
        std::set<const World*> seen;
        auto count = [&](const auto& entry) {
            bytes += entry.signature.capacity() + entry.selected.capacity() * sizeof(Entity) +
                     entry.transforms.capacity() * sizeof(TransformChange) +
                     entry.changedEntities.capacity() * sizeof(std::uint32_t);
            if (entry.entityDelta && seen.insert(entry.entityDelta.get()).second) {
                bytes += entry.entityDelta->storageBytes();
            }
            if (entry.scene && seen.insert(entry.scene.get()).second) {
                bytes += entry.scene->storageBytes();
            }
        };
        count(baseline_);
        for (const auto& entry : undo_) {
            count(entry);
        }
        for (const auto& entry : redo_) {
            count(entry);
        }
        return bytes;
    }
    bool canUndo() const {
        return !undo_.empty();
    }
    bool canRedo() const {
        return !redo_.empty();
    }
    void commit(World& world, Entity selection) {
        auto signature = sceneSignature(world);
        if (signature == baseline_.signature) {
            baseline_.selection = selection;
            baseline_.selected = selectionSnapshot(world, selection);
            return;
        }
        auto next = capture(world, selection, std::move(signature));
        compact(baseline_, next);
        Diagnostics::record("undo.commit", [&] {
            return std::string(baseline_.entityDelta           ? "entity delta"
                               : !baseline_.transforms.empty() ? "transform delta"
                                                               : "snapshot") +
                   " changed_entities=" + std::to_string(baseline_.changedEntities.size()) +
                   " transforms=" + std::to_string(baseline_.transforms.size());
        });
        push(undo_, std::move(baseline_));
        redo_.clear();
        baseline_ = std::move(next);
    }
    std::string error;
    bool lastRestoreAssetOnly = false;
    bool perform(World& world, Entity selection, std::function<void(bool)> action) {
        commit(world, selection);
        try {
            action(true);
        } catch (const std::exception& e) {
            error = e.what();
            return false;
        }
        auto next = capture(world, selection);
        compact(baseline_, next);
        push(undo_, std::move(baseline_));
        redo_.clear();
        baseline_ = std::move(next);
        baseline_.action = std::move(action);
        error.clear();
        return true;
    }
    // Record an already-applied filesystem-only action. The asset operation can
    // run on a worker; its completion is published on the editor thread without
    // cloning the (possibly large) scene snapshot.
    bool recordAssetApplied(World& world, Entity selection, std::function<void(bool)> action) {
        commit(world, selection);
        return recordAssetAppliedCommitted(world, selection, std::move(action));
    }
    // Synchronous callers keep the original all-or-nothing operation semantics.
    bool performAsset(World& world, Entity selection, std::function<void(bool)> action) {
        commit(world, selection);
        try {
            action(true);
        } catch (const std::exception& e) {
            error = e.what();
            return false;
        }
        return recordAssetAppliedCommitted(world, selection, std::move(action));
    }
    bool undo(World& world, Entity& selection) {
        return restore(world, selection, undo_, redo_);
    }
    bool redo(World& world, Entity& selection) {
        return restore(world, selection, redo_, undo_);
    }

  private:
    struct TransformChange {
        Entity entity;
        Transform value;
    };
    struct Entry {
        std::shared_ptr<World> scene;
        Entity selection;
        std::string signature;
        std::function<void(bool)> action;
        std::vector<Entity> selected;
        std::vector<TransformChange> transforms; // Target values; empty for snapshots.
        std::shared_ptr<World> entityDelta;
        std::vector<std::uint32_t> changedEntities;
        bool assetOnly = false;
    };
    Entry baseline_;
    std::deque<Entry> undo_, redo_;
    static constexpr std::size_t limit = 64;
    static std::vector<Entity> selectionSnapshot(World& world, Entity primary) {
        if (primary == hierarchyPrimary &&
            std::find(hierarchySelection.begin(), hierarchySelection.end(), primary) !=
                hierarchySelection.end()) {
            auto selected = hierarchySelection;
            selected.erase(std::remove_if(selected.begin(),
                                          selected.end(),
                                          [&](Entity e) { return !world.alive(e); }),
                           selected.end());
            return selected;
        }
        return world.alive(primary) ? std::vector<Entity>{primary} : std::vector<Entity>{};
    }
    bool recordAssetAppliedCommitted(World& world,
                                     Entity selection,
                                     std::function<void(bool)> action) {
        Entry next{baseline_.scene,
                   selection,
                   baseline_.signature,
                   std::move(action),
                   selectionSnapshot(world, selection)};
        next.assetOnly = true;
        push(undo_, std::move(baseline_));
        redo_.clear();
        baseline_ = std::move(next);
        error.clear();
        return true;
    }
    static std::vector<TransformChange> transformChanges(const World& before, World& after) {
        std::vector<TransformChange> changes;
        auto values = [](const Transform& t) {
            return std::array<float, 10>{t.position.x,
                                         t.position.y,
                                         t.position.z,
                                         t.rotation.x,
                                         t.rotation.y,
                                         t.rotation.z,
                                         t.rotation.w,
                                         t.scale.x,
                                         t.scale.y,
                                         t.scale.z};
        };
        after.eachReadOnly<Transform>([&](Entity entity, const Transform& current) {
            const auto* previous = before.tryGet<Transform>(entity);
            if (previous &&
                (values(*previous) != values(current) || previous->isStatic != current.isStatic)) {
                changes.push_back({entity, *previous});
            }
        });
        return changes;
    }
    static void compact(Entry& previous, const Entry& next) {
        auto& before = *previous.scene;
        auto& after = *next.scene;
        // Derived prefab trees allocate slots between editor commits. Sparse
        // deltas restore allocator metadata globally, so they cannot omit those
        // slots safely. Keep full snapshots whenever prefab foliage is present
        // or configured (including the first paint before proxies are expanded).
        auto prefabTrees = [](World& world) {
            bool found = false;
            world.eachReadOnly<TerrainTreeMember>(
                [&](Entity, const TerrainTreeMember&) { found = true; });
            world.eachReadOnly<Terrain>([&](Entity, const Terrain& terrain) {
                if (terrain.data) {
                    for (const auto& type : terrain.data->treeTypes) {
                        found |= materialExtensionEquals(type.asset, ".prefab");
                    }
                }
            });
            return found;
        };
        if (prefabTrees(before) || prefabTrees(after)) {
            return;
        }
        if (before.entities() == after.entities() &&
            sceneSignature(before, false) == sceneSignature(after, false)) {
            auto changes = transformChanges(before, after);
            if (!changes.empty()) {
                previous.transforms = std::move(changes);
                previous.scene.reset();
                std::string{}.swap(previous.signature);
                return;
            }
        }
        std::map<std::uint32_t, std::pair<Entity, Entity>> entities;
        for (auto e : before.entities()) {
            entities[e.index].first = e;
        }
        for (auto e : after.entities()) {
            entities[e.index].second = e;
        }
        std::vector<std::uint32_t> changed;
        for (const auto& item : entities) {
            const auto a = item.second.first, b = item.second.second;
            bool different = a != b;
            if (!different) {
                const std::vector<Entity> one{a};
                different = sceneSignature(before, true, &one) != sceneSignature(after, true, &one);
            }
            if (different) {
                changed.push_back(item.first);
            }
        }
        if (changed.empty()) {
            return;
        }
        auto delta = before.snapshotEntities(changed);
        // Dense edits can be smaller as a snapshot; retain that safe fallback.
        if (delta->storageBytes() >= before.storageBytes()) {
            return;
        }
        previous.entityDelta = std::move(delta);
        previous.changedEntities = std::move(changed);
        previous.scene.reset();
        std::string{}.swap(previous.signature);
    }
    static Entry capture(World& world, Entity selection, std::string signature = {}) {
        if (signature.empty()) {
            signature = sceneSignature(world);
        }
        return {world.snapshot(),
                selection,
                std::move(signature),
                {},
                selectionSnapshot(world, selection)};
    }
    static void push(std::deque<Entry>& stack, Entry entry) {
        if (stack.size() == limit) {
            stack.pop_front();
        }
        stack.push_back(std::move(entry));
        // Keep the newest undo even for a huge scene. Bound retained pool and
        // signature storage instead of always keeping 64 full scene snapshots.
        auto bytes = [&] {
            std::size_t total = 0;
            std::set<const World*> seen;
            for (const auto& item : stack) {
                total += item.signature.capacity() + item.selected.capacity() * sizeof(Entity) +
                         item.transforms.capacity() * sizeof(TransformChange) +
                         item.changedEntities.capacity() * sizeof(std::uint32_t);
                if (item.entityDelta && seen.insert(item.entityDelta.get()).second) {
                    total += item.entityDelta->storageBytes();
                }
                if (item.scene && seen.insert(item.scene.get()).second) {
                    total += item.scene->storageBytes();
                }
            }
            return total;
        };
        while (stack.size() > 1 && bytes() > 32 * 1024 * 1024) {
            stack.pop_front();
        }
    }
    bool restore(World& world, Entity& selection, std::deque<Entry>& from, std::deque<Entry>& to) {
        if (from.empty()) {
            return false;
        }
        const bool assetOnly = &from == &undo_ ? baseline_.assetOnly : from.back().assetOnly;
        std::shared_ptr<World> restored;
        std::string restoredSignature;
        std::vector<TransformChange> inverse;
        std::shared_ptr<World> inverseEntities;
        try {
            if (!assetOnly && from.back().entityDelta) {
                inverseEntities = world.snapshotEntities(from.back().changedEntities);
                restored = world.snapshot();
                restored->applyEntityDelta(*from.back().entityDelta, from.back().changedEntities);
                restoredSignature = sceneSignature(*restored);
            }
            if (!assetOnly && !from.back().transforms.empty()) {
                restored = world.snapshot();
                inverse.reserve(from.back().transforms.size());
                for (const auto& change : from.back().transforms) {
                    auto* value = restored->tryGet<Transform>(change.entity);
                    if (!value) {
                        throw std::runtime_error("Undo transform target no longer exists");
                    }
                    inverse.push_back({change.entity, *value});
                    *value = change.value;
                }
                restoredSignature = sceneSignature(*restored);
            }
            if (&from == &undo_) {
                if (baseline_.action) {
                    baseline_.action(false);
                }
            } else if (from.back().action) {
                from.back().action(true);
            }
        } catch (const std::exception& e) {
            error = e.what();
            return false;
        }
        error.clear();
        if (restored) {
            baseline_.scene.reset();
            std::string{}.swap(baseline_.signature);
            baseline_.transforms = std::move(inverse);
            baseline_.entityDelta = std::move(inverseEntities);
            baseline_.changedEntities = from.back().changedEntities;
        }
        push(to, std::move(baseline_));
        baseline_ = std::move(from.back());
        from.pop_back();
        if (restored) {
            baseline_.scene = std::move(restored);
            baseline_.signature = std::move(restoredSignature);
            baseline_.transforms.clear();
            baseline_.transforms.shrink_to_fit();
            baseline_.entityDelta.reset();
            std::vector<std::uint32_t>{}.swap(baseline_.changedEntities);
        }
        lastRestoreAssetOnly = assetOnly;
        if (assetOnly) {
            return true; // The live ECS/physics world was never changed.
        }
        world.restore(*baseline_.scene);
        selection = baseline_.selection;
        if (!world.alive(selection)) {
            selection = {};
        }
        hierarchySelection = baseline_.selected;
        hierarchyPrimary = selection;
        Diagnostics::record("undo.restore", [&] { return &from == &undo_ ? "undo" : "redo"; });
        return true;
    }
};
