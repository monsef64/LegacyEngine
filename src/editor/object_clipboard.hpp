#pragma once
#include "project/project_io.hpp"
#include <charconv>
#include <limits>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

// UI-independent subtree copying shared by the ImGui and Qt editors.
inline std::string copiedObjectName(World& world, const std::string& original) {
    std::string base = original;
    std::uint64_t next = 2;
    const auto start = original.rfind(" (");
    if (start != std::string::npos && original.back() == ')') {
        std::uint64_t number = 0;
        const char* first = original.data() + start + 2;
        const char* last = original.data() + original.size() - 1;
        const auto parsed = std::from_chars(first, last, number);
        if (parsed.ec == std::errc{} && parsed.ptr == last && number >= 1 &&
            number < std::numeric_limits<std::uint64_t>::max()) {
            base = original.substr(0, start);
            next = number + 1;
        }
    }
    std::unordered_set<std::string> used;
    world.each<ObjectName>([&](Entity, ObjectName& name) { used.insert(name.value); });
    for (;;) {
        std::string candidate = base + " (" + std::to_string(next) + ")";
        if (!used.count(candidate)) {
            return candidate;
        }
        if (next == std::numeric_limits<std::uint64_t>::max()) {
            base = original;
            next = 2;
        } else {
            ++next;
        }
    }
}

// Copy values before adding components: pool growth can invalidate references.
inline Entity
copyLevelObject(World& sourceWorld, Entity source, World& world, bool preserveParent = false) {
    if (!sourceWorld.alive(source)) {
        return {};
    }
    const Entity copy = world.create();
    auto component = [&](auto value) {
        using T = decltype(value);
        if (auto* original = sourceWorld.tryGet<T>(source)) {
            T data = *original;
            if constexpr (std::is_base_of_v<LightSettings, T>) {
                data.bake.clear();
            }
            world.add(copy, data);
        }
    };
    component(Transform{});
    component(MeshRenderer{});
    component(Collider{});
    component(Skybox{});
    component(ObjectActivity{});
    component(PrefabInstance{});
    component(PrefabMember{});
    component(DirectionalLight{});
    component(PointLight{});
    component(SpotLight{});
    component(AudioListener{});
    component(AudioSource{});
    component(RigidBody{});
    component(Water{});
    component(Decal{});
    component(CloudSystem{});
    component(Fog{});
    component(River{});
    component(BoneAttachment{});
    if (const auto* v = sourceWorld.tryGet<Vehicle>(source)) {
        world.add(copy, Vehicles::parse(Vehicles::settings(*v)));
    }
    component(ObjectName{});
    component(ObjectTag{});
    component(LuauScript{});
    component(Timer{});
    component(Wind{});

    component(Camera{});
    component(CharacterController{});
    component(FPSCamera{});
    component(TPSCamera{});
    if (const auto* r = sourceWorld.tryGet<Recoil>(source)) {
        world.add(copy, Recoils::parse(Recoils::settings(*r)));
    }
    component(NavMeshObstacle{});

    if (const auto* a = sourceWorld.tryGet<NavMeshAgent>(source)) {
        world.add(copy, Navigation::parseAgent(Navigation::agentSettings(*a)));
    }
    component(Raycast{});
    if (const auto* a = sourceWorld.tryGet<Animator>(source)) {
        world.add(copy, Animators::parse(Animators::settings(*a)));
    }
    component(Animation{});
    component(ParticleSystem{});
    component(LightShafts{});
    component(CameraEffects{});
    if (const auto* terrain = sourceWorld.tryGet<Terrain>(source)) {
        world.add(copy, *terrain);
    }
    if (const auto* original = sourceWorld.tryGet<Laser>(source)) {
        Laser laser;
        static_cast<LaserSettings&>(laser) = *original;
        world.add(copy, laser);
    }
    component(ObjectLayer{});
    component(InspectorOrder{});
    if (auto* animation = world.tryGet<Animation>(copy)) {
        *animation = Animation{animation->clip, animation->loop, animation->playOnStart};
    }
    if (auto* particles = world.tryGet<ParticleSystem>(copy)) {
        particles->stop();
        particles->started = false;
        particles->time = 0;
    }
    if (auto* audio = world.tryGet<AudioSource>(copy)) {
        audio->stop();
    }
    if (auto* camera = world.tryGet<Camera>(copy)) {
        camera->active = false;
    }
    if (preserveParent) {
        component(Parent{});
    }
    if (auto* name = world.tryGet<ObjectName>(copy)) {
        name->value = copiedObjectName(world, name->value);
    }
    return copy;
}
// Snapshot descendants before creating anything (source and destination may be identical).
inline Entity
copyLevelHierarchy(World& sourceWorld, Entity source, World& world, bool preserveParent = false) {
    if (!sourceWorld.alive(source)) {
        return {};
    }
    std::vector<Entity> originals{source}, copies;
    const auto entities = sourceWorld.entities();
    for (std::size_t i = 0; i < originals.size(); ++i) {
        for (auto e : entities) {
            if (!sourceWorld.has<TerrainTreeMember>(e) &&
                getParent(sourceWorld, e) == originals[i] &&
                std::find(originals.begin(), originals.end(), e) == originals.end()) {
                originals.push_back(e);
            }
        }
    }
    if (originals.size() > ProjectIO::maxObjects ||
        world.entities().size() > ProjectIO::maxObjects - originals.size()) {
        throw std::runtime_error("Copied hierarchy exceeds scene object limit");
    }
    for (auto e : originals) {
        copies.push_back(copyLevelObject(sourceWorld, e, world));
    }
    auto remap = [&](Entity e) {
        auto it = std::find(originals.begin(), originals.end(), e);
        return it == originals.end() ? (&sourceWorld == &world ? e : Entity{})
                                     : copies[std::size_t(it - originals.begin())];
    };
    for (std::size_t i = 0; i < originals.size(); ++i) {
        if (i > 0) {
            if (const auto* name = sourceWorld.tryGet<ObjectName>(originals[i])) {
                const auto value = *name;
                world.add(copies[i], value);
            }
        }
        const auto parent = getParent(sourceWorld, originals[i]);
        if (i || preserveParent) {
            setParent(world, copies[i], remap(parent));
        }
        if (auto* script = world.tryGet<LuauScript>(copies[i])) {
            for (auto* attachment : scriptSlots(*script)) {
                for (auto& [name, field] : attachment->fields) {
                    if (auto* ref = std::get_if<ScriptReference>(&field)) {
                        ref->entity = remap(ref->entity);
                    }
                }
            }
        }
        if (auto* c = world.tryGet<TPSCamera>(copies[i])) {
            c->target = remap(c->target);
            c->initialized = false;
            c->resolvedDistance = 0;
        }
        if (auto* b = world.tryGet<BoneAttachment>(copies[i])) {
            b->source = remap(b->source);
        }
        if (auto* camera = world.tryGet<Camera>(copies[i])) {
            camera->targetEntity = remap(camera->targetEntity);
        }
    }
    return copies.front();
}
inline Entity duplicateLevelObject(World& world, Entity source) {
    return copyLevelHierarchy(world, source, world, true);
}
// Clipboard owns a detached copy, not a live reference to the source entity.
class ObjectClipboard {
  public:
    bool available() const {
        return data_ != nullptr;
    }
    void copy(World& world, Entity source) {
        if (!world.alive(source)) {
            return;
        }
        auto data = std::make_unique<World>();
        const auto entity = copyLevelHierarchy(world, source, *data);
        // Copy suffix is applied when pasting, not while storing the clipboard.
        if (auto* name = world.tryGet<ObjectName>(source)) {
            data->add(entity, *name);
        }
        data_ = std::move(data);
        entity_ = entity;
    }
    void clear() {
        data_.reset();
        entity_ = {};
    }
    Entity paste(World& world) {
        if (!data_) {
            return {};
        }
        auto before = world.snapshot();
        try {
            return copyLevelHierarchy(*data_, entity_, world);
        } catch (...) {
            world.adopt(std::move(*before));
            throw;
        }
    }

  private:
    std::unique_ptr<World> data_;
    Entity entity_;
};
