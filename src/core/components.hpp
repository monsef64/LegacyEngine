#include "core/frame_id_set.hpp"
// The components the engine itself understands. Attach them to entities with
// World::add() (see ecs.hpp) and change their values whenever you like: the
// renderer and the physics pick the changes up on the next frame.

#pragma once
#include <cctype>

#include "animation/animation_component.hpp"
#include "animation/animator_component.hpp"
#include "animation/bone_attachment.hpp"
#include "audio/audio_source.hpp"
#include "core/ecs.hpp"
#include "core/math.hpp"
#include "core/timer.hpp"
#include "ui/gameplay_ui.hpp"
#include "effects/camera_effects.hpp"
#include "effects/decal.hpp"
#include "effects/environment.hpp"
#include "effects/fog.hpp"
#include "effects/laser.hpp"
#include "effects/light_shafts.hpp"
#include "effects/recoil.hpp"
#include "effects/wind.hpp"
#include "gameplay/tps_camera.hpp"
#include "lighting/light.hpp"
#include "materials/material.hpp"
#include "memory/resource_lease.hpp"
#include "models/model_ownership.hpp"
#include "navigation/navmesh_agent.hpp"
#include "navigation/navmesh_obstacle.hpp"
#include "particles/particle_system.hpp"
#include "physics/vehicle.hpp"
#include "rendering/mesh.hpp"
#include "rendering/skybox.hpp"
#include "terrain/terrain.hpp"
#include <functional>
#include <map>
#include <string>
#include <unordered_set>
#include <variant>
#include <vector>

// Human-readable label used by the level object list.
struct ObjectTag {
    std::string value = "Untagged";
};

struct ObjectName {
    std::string value;
};

// Where the entity is, how it is turned and how big it is.
struct Transform {
    Vec3 position;                   // metres
    Quat rotation;                   // see axisAngle() in math.hpp
    Vec3 scale = {1.0f, 1.0f, 1.0f}; // 2 is twice the size of the mesh
    bool isStatic = false;           // editor/baking eligibility; does not freeze physics
};

// Draws a mesh at the entity's Transform.
struct MeshRenderer {
    MeshHandle mesh;                 // from Renderer::createMesh()
    Vec3 color = {1.0f, 1.0f, 1.0f}; // red, green and blue, each from 0 to 1
    bool checkerboard = false;       // repeating 1 m squares in local XZ
    float specular = 0.0f;           // highlight strength (0 is matte)
    std::string material;            // project-relative .mat; empty uses legacy Diffuse values
    MaterialProperties materialValues;
    unsigned materialOverrides = 0; // per-instance script overrides; never edits shared asset
    std::string model;    // project-relative baked .mesh; empty selects a built-in primitive
    std::string lightmap; // generated direct-light atlas, square-root RGB encoded in TGA
    int lightmapGrid = 0; // automatically generated per-triangle UV chart grid
    bool castShadow = true;
    // Runtime-only, copied by ECS/Undo. Serialized mesh/material assignments stay unchanged.
    LowMemory::ResourceLease meshLease;
    LowMemory::ResourceLease shaderLease;
    mutable LowMemory::ResourceLease textureLease; // render-thread resident variants
    std::shared_ptr<const MaterialProperties> materialLease;
    std::shared_ptr<const ModelAssetOwnership> modelLease;
};

enum class ColliderShape { Box, Sphere, Capsule, Cone, Mesh };

// A solid shape around the entity that other colliders cannot pass through. It
// follows the entity's Transform, scale included.
//
// On its own, a collider makes an obstacle that never moves by itself (a floor,
// a wall). Add a RigidBody as well for an object that falls and gets pushed.
struct Collider {
    Vec3 size = {1.0f, 1.0f, 1.0f}; // metres, before the Transform's scale
    Vec3 center;                    // of the box, measured from the entity's origin
    float friction = 0.5f;          // 0 slides like ice, 1 grips
    float bounciness = 0.0f;        // 0 does not bounce, 1 bounces back all the way
    ColliderShape shape = ColliderShape::Box;
    // Sphere: radius. Capsule: radius and distance between hemisphere centres, along Y.
    // Use uniform Transform scale for round shapes (non-uniform scales use the largest radial
    // scale).
    float radius = 0.5f;
    float height = 1.0f;
    bool isTrigger = false;
    std::string model;  // Triangle mesh source .mesh; empty follows this entity's rendered model
    int meshDetail = 8; // detail 2..15; 15 preserves triangles, smaller is simpler
};

// Backward-compatible name: existing box scene code remains valid.
using BoxCollider = Collider;

// Hands the entity over to the physics simulation, which then moves its
// Transform: it falls, and colliders stop it and push it around.
//
// Game code stays in charge: assign to the Transform or to the velocities below
// and the simulation carries on from the new values.
struct RigidBody {
    float mass = 1.0f;      // kilograms; at 0, gravity and pushes do not move it
    bool useGravity = true; // switch off to keep it floating
    Vec3 linearVelocity;    // metres per second
    Vec3 angularVelocity;   // radians per second around each axis
    float drag = 0, angularDrag = 0;
    bool isKinematic = false;
    bool floatOnRivers = false; // Opt-in submerged-volume buoyancy on enabled rivers.
    Vec3 force, impulse;
};

struct ScriptReference {
    std::string type; // GameObject or registered component name; never a VM pointer.
    Entity entity{};
};
using ScriptField = std::variant<bool, int, float, std::string, Vec3, ScriptReference>;

// Luau source asset. Runtime VM state is never serialized.
struct ScriptAttachment {
    std::string path;
    bool enabled = true;
    using FieldNode = std::pair<const std::string, ScriptField>;
    std::map<std::string,
             ScriptField,
             std::less<std::string>,
             LowMemory::TrackedAllocator<FieldNode, LowMemory::Tag::Level>>
        fields;
};

// Storage only: each attachment is presented as its own named component.
// The inherited first slot preserves legacy native/scene Script API access.
struct LuauScript : ScriptAttachment {
    std::vector<ScriptAttachment> additional;
    LuauScript() = default;
    LuauScript(std::string source, bool active = true) {
        path = std::move(source);
        enabled = active;
    }
};
inline std::vector<ScriptAttachment*> scriptSlots(LuauScript& scripts) {
    std::vector<ScriptAttachment*> result{&scripts};
    for (auto& script : scripts.additional) {
        result.push_back(&script);
    }
    return result;
}
inline std::vector<const ScriptAttachment*> scriptSlots(const LuauScript& scripts) {
    std::vector<const ScriptAttachment*> result{&scripts};
    for (const auto& script : scripts.additional) {
        result.push_back(&script);
    }
    return result;
}
inline bool scriptSourcePath(const std::string& path) {
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }
    auto ext = path.substr(dot);
    for (auto& c : ext) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext == ".luau" || ext == ".lua" || ext == ".ls";
}
inline bool attachScript(World& world, Entity entity, const std::string& path) {
    if (!world.alive(entity) || path.size() > 4096 || path.find('\0') != std::string::npos ||
        path.empty() || path.front() == '/' || path.find(':') != std::string::npos ||
        path.find('\\') != std::string::npos || path == ".." || path.rfind("../", 0) == 0 ||
        path.find("/../") != std::string::npos || !scriptSourcePath(path)) {
        return false;
    }
    auto* scripts = world.tryGet<LuauScript>(entity);
    if (!scripts) {
        world.add(entity, LuauScript{path});
        return true;
    }
    // Named script lookups must remain unambiguous on an object.
    auto name = [](const std::string& p) {
        auto start = p.find_last_of("/\\");
        start = start == std::string::npos ? 0 : start + 1;
        return p.substr(start, p.find_last_of('.') - start);
    };
    for (const auto* item : scriptSlots(*scripts)) {
        if (!item->path.empty() && name(item->path) == name(path)) {
            return false;
        }
    }
    if (scripts->path.empty()) {
        scripts->path = path;
        scripts->enabled = true;
        scripts->fields.clear();
    } else {
        if (scripts->additional.size() >= 63) {
            return false;
        }
        ScriptAttachment item;
        item.path = path;
        scripts->additional.push_back(std::move(item));
    }
    return true;
}
inline void removeScriptSlot(World& world, Entity entity, std::size_t index) {
    auto* scripts = world.tryGet<LuauScript>(entity);
    if (!scripts) {
        return;
    }
    if (index == 0) {
        if (scripts->additional.empty()) {
            world.remove<LuauScript>(entity);
            return;
        }
        static_cast<ScriptAttachment&>(*scripts) = std::move(scripts->additional.front());
        scripts->additional.erase(scripts->additional.begin());
    } else if (index <= scripts->additional.size()) {
        scripts->additional.erase(scripts->additional.begin() + index - 1);
    }
}

struct EditorComponentPayload {
    Entity entity;
    int type;
};

// Cameras look along local -Z; rotation lives in the GameObject Transform.
struct Camera {
    bool active = false, orthographic = false;
    float fieldOfView = 60, nearClip = .1f, farClip = 1000, orthographicSize = 10;
    float viewportX = 0, viewportY = 0, viewportWidth = 1, viewportHeight = 1;
    Entity targetEntity{}; // generation-safe target, or a fixed world-space point
    Vec3 target, followOffset;
    bool tracking = false, following = false;
    float shakeIntensity = 0, shakeRemaining = 0, shakePhase = 0;
    float aspect = 16.0f / 9; // Current Game viewport aspect, supplied by the editor.
};

// Absent means active, preserving old scenes. Parent deactivation propagates.
struct ObjectActivity {
    bool enabled = true;
};
struct Parent {
    Entity entity;
    Transform previous;
};
// Render-only, stack-scoped visibility. Never serialized or used by simulation.
namespace RenderVisibility {
using Bounds = std::function<bool(Entity, const Transform&, Vec3, Vec3)>;
inline thread_local const World* world = nullptr;
inline thread_local const FrameIdSet* hidden = nullptr;
inline thread_local const Bounds* bounds = nullptr;
inline std::uint64_t key(Entity e) {
    return (std::uint64_t(e.generation) << 32) | e.index;
}
inline bool visible(const World& w, Entity e, const Transform& t, Vec3 low, Vec3 high) {
    return world != &w || !bounds || (*bounds)(e, t, low, high);
}
struct Scope {
    const World* oldWorld = world;
    const FrameIdSet* oldHidden = hidden;
    const Bounds* oldBounds = bounds;
    Scope(const World* w, const FrameIdSet* h, const Bounds* b) {
        world = w;
        hidden = h;
        bounds = b;
    }
    ~Scope() {
        world = oldWorld;
        hidden = oldHidden;
        bounds = oldBounds;
    }
};
} // namespace RenderVisibility
inline bool isActive(const World& world, Entity entity) {
    if (RenderVisibility::world == &world && RenderVisibility::hidden &&
        RenderVisibility::hidden->count(RenderVisibility::key(entity))) {
        return false;
    }
    for (unsigned depth = 0; depth < 128 && world.alive(entity); ++depth) {
        if (const auto* state = world.tryGet<ObjectActivity>(entity); state && !state->enabled) {
            return false;
        }
        const auto* parent = world.tryGet<Parent>(entity);
        if (!parent) {
            return true;
        }
        entity = parent->entity;
    }
    return false;
}
inline void setObjectActive(World& world, Entity entity, bool enabled) {
    world.add(entity, ObjectActivity{enabled});
}

// Asset linkage belongs to an instance root, never to the prefab asset itself.
struct PrefabInstance {
    std::string asset;
};
// Explicit template membership; parenting alone never makes a scene object a prefab member.
struct PrefabMember {};
struct DestroyAfter {
    float seconds = 0;
};

// Dynamic upright capsule controller. Commands are applied at fixed physics steps.
struct CharacterController {
    float speed = 4.5f, sprintMultiplier = 1.7f, jumpSpeed = 6, groundProbe = .12f;
    bool canMove = true, canJump = true, canSprint = true;
    bool isGrounded = false, isJumping = false, isMoving = false, isSprinting = false;
    Vec3 movement;
    bool sprintRequested = false, jumpRequested = false;
    bool jumpAscending = false; // Runtime intent: distinguish a commanded jump from contact lift.
    float groundSlopeVelocity = 0; // Runtime-only slope ascent; do not launch off a crest.
};
struct FPSCamera {
    bool isFreecam = true, mouseLook = true;
    float sensitivity = .12f, speed = 6;
    float yaw = 0, pitch = 0;
    bool initialized = false;
};

struct InspectorOrder {
    std::vector<int> types;
};
struct ObjectLayer {
    int value = 0;
};
struct Raycast {
    int type = 0; // Line, LineOfSight fan, Sphere overlap
    float distance = 20, radius = 1, angle = 180;
    int samples = 25;
    Vec3 offset;
    unsigned layerMask = 0xffffffffu;
    bool includeTriggers = true;
};

// Derived terrain prefab entities are rebuilt from .terrain placement records.
// They participate in normal rendering/physics but are not independently saved.
struct TerrainTreeMember {
    Entity terrain{}, anchor{};
    std::string key; // Only the placement wrapper carries a reuse key.
};
