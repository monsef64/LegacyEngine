#pragma once
#include "animation/animator_controller.hpp"
#include "assets/assets.hpp"
#include "core/hierarchy.hpp"
#include "effects/camera_effects_io.hpp"
#include "effects/laser_io.hpp"
#include "effects/light_shafts_io.hpp"
#include "particles/particle_io.hpp"
#include "project/project_json.hpp"
#include "scene/camera.hpp"
#include "scene/scene_camera.hpp"

#include "terrain/terrain_editor_settings.hpp"
#include "terrain/terrain_io.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <vector>

// Versioned, portable text format. Meshes use catalog indices, never GPU IDs.
namespace ProjectIO {
using Meshes = std::array<MeshHandle, 6>; // Grid, Plane, Cube, Sphere, Capsule, Cone
constexpr std::size_t maxBytes = 16 * 1024 * 1024, maxObjects = 10000, maxScript = 64 * 1024;
inline void require(bool ok) {
    if (!ok) {
        throw std::runtime_error("Invalid or unsupported project file");
    }
}
inline Json encodeTerrainEditorSettings(const Terrains::EditorSettings& settings) {
    require(validEditorSettings(settings));
    return Json{{"tool", settings.tool},
                {"layer", settings.layer},
                {"resolution", settings.resolution},
                {"brushShape", settings.brushShape},
                {"tab", settings.tab},
                {"grassType", settings.grassType},
                {"treeType", settings.treeType},
                {"radius", settings.radius},
                {"strength", settings.strength},
                {"falloff", settings.falloff},
                {"flattenHeight", settings.flattenHeight},
                {"terrainSize", settings.terrainSize},
                {"importScale", settings.importScale},
                {"importOffset", settings.importOffset},
                {"resizeSize", settings.resizeSize},
                {"foliageRate", settings.foliageRate},
                {"foliageRandom", settings.foliageRandom},
                {"terrainAsset", settings.terrainAsset},
                {"heightmap", settings.heightmap}};
}
inline Terrains::EditorSettings decodeTerrainEditorSettings(const Json& stored) {
    Terrains::EditorSettings result;
    if (!stored.is_object()) {
        return result;
    }
    auto integer = [&](const char* key, int fallback) {
        if (!stored.contains(key) || !stored.at(key).is_number_integer()) {
            return fallback;
        }
        const double value = stored.at(key).get<double>();
        return std::isfinite(value) && value >= std::numeric_limits<int>::min() &&
                       value <= std::numeric_limits<int>::max()
                   ? static_cast<int>(value)
                   : fallback;
    };
    auto number = [&](const char* key, float fallback) {
        if (!stored.contains(key) || !stored.at(key).is_number()) {
            return fallback;
        }
        const double value = stored.at(key).get<double>();
        return std::isfinite(value) && std::abs(value) <= 1000000.0
                   ? static_cast<float>(value)
                   : fallback;
    };
    auto text = [&](const char* key, const std::string& fallback) {
        return stored.contains(key) && stored.at(key).is_string()
                   ? stored.at(key).get<std::string>()
                   : fallback;
    };
    result.tool = integer("tool", result.tool);
    result.layer = integer("layer", result.layer);
    result.resolution = integer("resolution", result.resolution);
    result.brushShape = integer("brushShape", result.brushShape);
    result.tab = integer("tab", result.tab);
    result.grassType = integer("grassType", result.grassType);
    result.treeType = integer("treeType", result.treeType);
    result.radius = number("radius", result.radius);
    result.strength = number("strength", result.strength);
    result.falloff = number("falloff", result.falloff);
    result.flattenHeight = number("flattenHeight", result.flattenHeight);
    result.terrainSize = number("terrainSize", result.terrainSize);
    result.importScale = number("importScale", result.importScale);
    result.importOffset = number("importOffset", result.importOffset);
    result.resizeSize = number("resizeSize", result.resizeSize);
    result.foliageRate = number("foliageRate", result.foliageRate);
    if (stored.contains("foliageRandom") && stored.at("foliageRandom").is_number_integer()) {
        const double seed = stored.at("foliageRandom").get<double>();
        if (std::isfinite(seed) && seed >= 0 && seed <= UINT32_MAX) {
            result.foliageRandom = static_cast<std::uint32_t>(seed);
        }
    }
    result.terrainAsset = text("terrainAsset", result.terrainAsset);
    result.heightmap = text("heightmap", result.heightmap);
    return sanitizeEditorSettings(std::move(result));
}
inline float gameplayUINumber(const Json& value, double limit) {
    require(value.is_number());
    const double number = value.get<double>();
    require(std::isfinite(number) && std::abs(number) <= limit);
    return static_cast<float>(number);
}
inline GameplayUIColor gameplayUIColor(const Json& value) {
    require(value.is_array() && value.size() == 4);
    GameplayUIColor result{gameplayUINumber(value[0], 1),
                           gameplayUINumber(value[1], 1),
                           gameplayUINumber(value[2], 1),
                           gameplayUINumber(value[3], 1)};
    require(result.r >= 0 && result.g >= 0 && result.b >= 0 && result.a >= 0);
    return result;
}
inline bool gameplayUIString(const std::string& value, std::size_t maximum, bool allowEmpty) {
    return value.size() <= maximum && (allowEmpty || !value.empty()) &&
           value.find('\0') == std::string::npos;
}
inline Json gameplayUISettings(const GameplayUI& canvas) {
    require(canvas.width >= 1 && canvas.width <= 8192 && canvas.height >= 1 &&
            canvas.height <= 8192 && canvas.elements.size() <= gameplayUIMaxElements);
    Json elements = Json::array();
    std::set<std::uint32_t> ids;
    for (const auto& element : canvas.elements) {
        require(ids.insert(element.id).second &&
                static_cast<unsigned>(element.type) <= static_cast<unsigned>(GameplayUIType::Slider) &&
                static_cast<unsigned>(element.anchor) <=
                    static_cast<unsigned>(GameplayUIAnchor::RightBottom) &&
                gameplayUIString(element.name, 128, false) &&
                gameplayUIString(element.text, 4096, true) &&
                gameplayUIImagePathValid(element.imagePath) &&
                std::isfinite(element.x) && std::abs(element.x) <= 8192 &&
                std::isfinite(element.y) && std::abs(element.y) <= 8192 &&
                std::isfinite(element.width) && element.width >= 1 && element.width <= 8192 &&
                std::isfinite(element.height) && element.height >= 1 && element.height <= 8192 &&
                std::isfinite(element.fontSize) && element.fontSize >= 8 &&
                element.fontSize <= 256 && std::isfinite(element.value) &&
                std::abs(element.value) <= 1000000 && std::isfinite(element.minimum) &&
                std::isfinite(element.maximum) && element.minimum <= element.maximum &&
                std::abs(element.minimum) <= 1000000 && std::abs(element.maximum) <= 1000000 &&
                gameplayUIString(element.clickEvent, 128, true) &&
                gameplayUIString(element.changeEvent, 128, true) &&
                gameplayUIString(element.enterEvent, 128, true) &&
                gameplayUIString(element.leaveEvent, 128, true));
        auto color = [](const GameplayUIColor& value) {
            return Json::array({value.r, value.g, value.b, value.a});
        };
        for (float component : {element.color.r,
                                element.color.g,
                                element.color.b,
                                element.color.a,
                                element.textColor.r,
                                element.textColor.g,
                                element.textColor.b,
                                element.textColor.a}) {
            require(std::isfinite(component) && component >= 0 && component <= 1);
        }
        if (element.type == GameplayUIType::Slider) {
            require(element.value >= element.minimum && element.value <= element.maximum);
        }
        Json stored{{"id", element.id},
                    {"type", static_cast<int>(element.type)},
                    {"anchor", static_cast<int>(element.anchor)},
                    {"name", element.name},
                    {"text", element.text},
                    {"position", Json::array({element.x, element.y})},
                    {"size", Json::array({element.width, element.height})},
                    {"fontSize", element.fontSize},
                    {"color", color(element.color)},
                    {"textColor", color(element.textColor)},
                    {"visible", element.visible},
                    {"enabled", element.enabled},
                    {"blocksInput", element.blocksInput},
                    {"checked", element.checked},
                    {"value", element.value},
                    {"minimum", element.minimum},
                    {"maximum", element.maximum},
                    {"events",
                     Json{{"click", element.clickEvent},
                          {"change", element.changeEvent},
                          {"enter", element.enterEvent},
                          {"leave", element.leaveEvent}}}};
        if (!element.imagePath.empty()) {
            stored["image"] = element.imagePath;
        }
        elements.push_back(std::move(stored));
    }
    return Json{{"width", canvas.width},
                {"height", canvas.height},
                {"editor2D", canvas.editor2D},
                {"elements", std::move(elements)}};
}
inline Json canvasSettings(const Canvas& canvas) {
    require(canvasAssetPathValid(canvas.rml, ".rml") &&
            canvasAssetPathValid(canvas.rcss, ".rcss"));
    return Json{{"enabled", canvas.enabled}, {"rml", canvas.rml}, {"rcss", canvas.rcss}};
}
inline Canvas parseCanvas(const Json& value) {
    require(value.is_object() && value.contains("enabled") && value.at("enabled").is_boolean() &&
            value.contains("rml") && value.at("rml").is_string() && value.contains("rcss") &&
            value.at("rcss").is_string());
    Canvas result;
    result.enabled = value.at("enabled").get<bool>();
    result.rml = value.at("rml").get<std::string>();
    result.rcss = value.at("rcss").get<std::string>();
    require(canvasAssetPathValid(result.rml, ".rml") &&
            canvasAssetPathValid(result.rcss, ".rcss"));
    return result;
}
inline GameplayUI parseGameplayUI(const Json& value) {
    require(value.is_object());
    GameplayUI result;
    require(value.contains("width") && value["width"].is_number_integer() &&
            value.contains("height") && value["height"].is_number_integer());
    const auto width = value["width"].get<std::int64_t>();
    const auto height = value["height"].get<std::int64_t>();
    require(width >= 1 && width <= 8192 && height >= 1 && height <= 8192);
    result.width = static_cast<int>(width);
    result.height = static_cast<int>(height);
    result.editor2D = value.value("editor2D", true);
    require(value.contains("elements") && value["elements"].is_array() &&
            value["elements"].size() <= gameplayUIMaxElements);
    std::set<std::uint32_t> ids;
    for (const auto& stored : value["elements"]) {
        require(stored.is_object() && stored.contains("id") &&
                stored["id"].is_number_integer());
        const auto id = stored["id"].get<std::int64_t>();
        require(id >= 0 && static_cast<std::uint64_t>(id) <= UINT32_MAX);
        GameplayUIElement element;
        element.id = static_cast<std::uint32_t>(id);
        require(ids.insert(element.id).second);
        require(stored.contains("type") && stored.at("type").is_number_integer() &&
                stored.contains("anchor") && stored.at("anchor").is_number_integer());
        const auto type = stored.at("type").get<int>();
        const auto anchor = stored.at("anchor").get<int>();
        require(type >= 0 && type <= static_cast<int>(GameplayUIType::Slider) && anchor >= 0 &&
                anchor <= static_cast<int>(GameplayUIAnchor::RightBottom));
        element.type = static_cast<GameplayUIType>(type);
        element.anchor = static_cast<GameplayUIAnchor>(anchor);
        element.name = stored.at("name").get<std::string>();
        element.text = stored.at("text").get<std::string>();
        element.imagePath = stored.value("image", std::string{});
        require(gameplayUIString(element.name, 128, false) &&
                gameplayUIString(element.text, 4096, true) &&
                gameplayUIImagePathValid(element.imagePath));
        const auto& position = stored.at("position");
        const auto& size = stored.at("size");
        require(position.is_array() && position.size() == 2 && size.is_array() && size.size() == 2);
        element.x = gameplayUINumber(position[0], 8192);
        element.y = gameplayUINumber(position[1], 8192);
        element.width = gameplayUINumber(size[0], 8192);
        element.height = gameplayUINumber(size[1], 8192);
        element.fontSize = gameplayUINumber(stored.at("fontSize"), 256);
        element.color = gameplayUIColor(stored.at("color"));
        element.textColor = gameplayUIColor(stored.at("textColor"));
        element.visible = stored.at("visible").get<bool>();
        element.enabled = stored.at("enabled").get<bool>();
        element.blocksInput = stored.at("blocksInput").get<bool>();
        element.checked = stored.at("checked").get<bool>();
        element.value = gameplayUINumber(stored.at("value"), 1000000);
        element.minimum = gameplayUINumber(stored.at("minimum"), 1000000);
        element.maximum = gameplayUINumber(stored.at("maximum"), 1000000);
        require(element.width >= 1 && element.height >= 1 && element.fontSize >= 8 &&
                element.minimum <= element.maximum);
        if (element.type == GameplayUIType::Slider) {
            require(element.value >= element.minimum && element.value <= element.maximum);
        }
        const auto& events = stored.at("events");
        require(events.is_object());
        element.clickEvent = events.at("click").get<std::string>();
        element.changeEvent = events.at("change").get<std::string>();
        element.enterEvent = events.at("enter").get<std::string>();
        element.leaveEvent = events.at("leave").get<std::string>();
        require(gameplayUIString(element.clickEvent, 128, true) &&
                gameplayUIString(element.changeEvent, 128, true) &&
                gameplayUIString(element.enterEvent, 128, true) &&
                gameplayUIString(element.leaveEvent, 128, true));
        result.elements.push_back(std::move(element));
    }
    return result;
}
inline float number(std::istream& in) {
    float v = 0;
    in >> v;
    require(bool(in) && std::isfinite(v) && std::abs(v) <= 1e6f);
    return v;
}
inline void writeVec(std::ostream& out, Vec3 v) {
    out << v.x << ' ' << v.y << ' ' << v.z << ' ';
}
inline Vec3 readVec(std::istream& in) {
    const float x = number(in), y = number(in), z = number(in);
    return {x, y, z};
}
inline void writeTransform(std::ostream& out, const Transform& t) {
    writeVec(out, t.position);
    out << t.rotation.x << ' ' << t.rotation.y << ' ' << t.rotation.z << ' ' << t.rotation.w << ' ';
    writeVec(out, t.scale);
}
inline Transform readTransform(std::istream& in) {
    Transform t;
    t.position = readVec(in);
    t.rotation.x = number(in);
    t.rotation.y = number(in);
    t.rotation.z = number(in);
    t.rotation.w = number(in);
    t.scale = readVec(in);
    return t;
}
inline std::vector<Entity> persistentEntities(World& world) {
    auto entities = world.entities();
    entities.erase(std::remove_if(entities.begin(),
                                  entities.end(),
                                  [&](Entity e) { return world.has<TerrainTreeMember>(e); }),
                   entities.end());
    return entities;
}
inline std::string encodeLegacy(World& world,
                                std::string_view source,
                                const OrbitCamera& camera,
                                const Meshes& meshes,
                                std::string_view assetDirectory = {}) {
    require(source.size() <= maxScript);
    const auto entities = persistentEntities(world);
    require(entities.size() <= maxObjects);
    auto entityIndex = [&](Entity target) {
        int index = -1;
        for (std::size_t i = 0; i < entities.size(); ++i) {
            if (entities[i] == target) {
                index = static_cast<int>(i);
            }
        }
        return index;
    };
    std::ostringstream out;
    out << std::setprecision(9) << "LegacyEngineProject 41\n";
    out << std::quoted(std::string{}) << '\n' << std::quoted(std::string(assetDirectory)) << '\n';
    writeVec(out, camera.target);
    out << camera.yaw << ' ' << camera.pitch << ' ' << camera.distance << ' ' << camera.fieldOfView
        << '\n';
    out << entities.size() << '\n';

    for (Entity e : entities) {
        std::uint64_t mask =
            (world.has<ObjectName>(e) ? 1 : 0) | (world.has<Transform>(e) ? 2 : 0) |
            (world.has<MeshRenderer>(e) ? 4 : 0) | (world.has<Collider>(e) ? 8 : 0) |
            (world.has<RigidBody>(e) ? 16 : 0) | 0 | (world.has<Camera>(e) ? 64 : 0) |
            (world.has<AudioSource>(e) ? 128 : 0) | (world.has<AudioListener>(e) ? 256 : 0) |
            (world.has<DirectionalLight>(e) ? 512 : 0) | (world.has<PointLight>(e) ? 1024 : 0) |
            (world.has<SpotLight>(e) ? 2048 : 0) | (world.has<Skybox>(e) ? 4096 : 0) |
            (world.has<ObjectActivity>(e) ? 8192 : 0) | (world.has<PrefabInstance>(e) ? 16384 : 0) |
            (world.has<CharacterController>(e) ? 32768 : 0) |
            (world.has<FPSCamera>(e) ? 65536 : 0) | (world.has<ObjectLayer>(e) ? 131072 : 0) |
            (world.has<InspectorOrder>(e) ? 262144 : 0) | (world.has<Raycast>(e) ? 524288 : 0) |
            (world.has<Animation>(e) ? 1048576 : 0) | (world.has<ParticleSystem>(e) ? 2097152 : 0) |
            (world.has<Laser>(e) ? 4194304 : 0) | (world.has<LightShafts>(e) ? 8388608 : 0) |
            (world.has<Terrain>(e) ? 16777216 : 0) | (world.has<CameraEffects>(e) ? 33554432 : 0) |
            (world.has<Fog>(e) ? 67108864 : 0) | (world.has<CloudSystem>(e) ? 134217728 : 0) |
            (world.has<River>(e) ? 268435456 : 0) | (world.has<Vehicle>(e) ? 536870912u : 0u) |
            (world.has<Water>(e) ? 1073741824u : 0u) |
            (world.has<BoneAttachment>(e) ? 2147483648u : 0u) |
            (world.has<TPSCamera>(e) ? 4294967296ull : 0ull) |
            (world.has<NavMeshAgent>(e) ? 8589934592ull : 0ull) |
            (world.has<NavMeshObstacle>(e) ? 17179869184ull : 0ull) |
            (world.has<Animator>(e) ? 34359738368ull : 0ull) |
            (world.has<Canvas>(e) ? 68719476736ull : 0ull) |
            (world.has<Decal>(e) ? 137438953472ull : 0ull) |
            (world.has<Recoil>(e) ? 274877906944ull : 0ull);
        int parent = -1;
        const Entity p = getParent(world, e);
        for (std::size_t i = 0; i < entities.size(); ++i) {
            if (entities[i] == p) {
                parent = static_cast<int>(i);
            }
        }
        out << mask << ' ' << parent << ' ';
        if (auto* n = world.tryGet<ObjectName>(e)) {
            out << std::quoted(n->value) << ' ';
        }
        if (auto* t = world.tryGet<Transform>(e)) {
            writeTransform(out, *t);
            out << t->isStatic << ' ';
        }
        if (auto* m = world.tryGet<MeshRenderer>(e)) {
            int mesh = -1;
            for (int i = 0; i < 6; ++i) {
                if (meshes[i].id == m->mesh.id) {
                    mesh = i;
                }
            }
            require(m->model.empty() ||
                    (materialPathValid(m->model) &&
                     (sourceModelAsset(m->model) ||
                      std::filesystem::path(m->model).extension() == ".mesh" ||
                      std::filesystem::path(m->model).extension() == ".model" ||
                      std::filesystem::path(m->model).extension() == ".lemesh")));
            require(mesh >= 0 || !m->model.empty());
            if (!m->model.empty()) {
                mesh = 2;
            }
            out << mesh << ' ';
            writeVec(out, m->color);
            out << m->checkerboard << ' ' << m->specular << ' ';
            require(m->material.empty() || materialAsset(m->material));
            require(m->materialOverrides <= 255 && validMaterial(m->materialValues));
            require(m->lightmapGrid >= 0 && m->lightmapGrid <= 2048 &&
                    (m->lightmap.empty() || (materialPathValid(m->lightmap) &&
                                             (AssetManager::extension(m->lightmap) == ".tga" ||
                                              AssetManager::extension(m->lightmap) == ".png" ||
                                              AssetManager::extension(m->lightmap) == ".letex"))));
            out << std::quoted(m->material) << ' ' << m->materialOverrides << ' '
                << std::quoted(materialJson(m->materialValues).dump()) << ' '
                << std::quoted(m->model) << ' ' << std::quoted(m->lightmap) << ' '
                << m->lightmapGrid << ' ' << m->castShadow << ' ';
        }
        if (auto* c = world.tryGet<Collider>(e)) {
            writeVec(out, c->size);
            writeVec(out, c->center);
            out << c->friction << ' ' << c->bounciness << ' ' << static_cast<int>(c->shape) << ' '
                << c->radius << ' ' << c->height << ' ' << c->isTrigger << ' '
                << std::quoted(c->model) << ' ' << c->meshDetail << ' ';
            require(c->meshDetail >= 2 && c->meshDetail <= 15);
            require(c->model.empty() ||
                    (materialPathValid(c->model) &&
                     (sourceModelAsset(c->model) ||
                      std::filesystem::path(c->model).extension() == ".mesh" ||
                      std::filesystem::path(c->model).extension() == ".model" ||
                      std::filesystem::path(c->model).extension() == ".lemesh")));
        }
        if (auto* b = world.tryGet<RigidBody>(e)) {
            out << b->mass << ' ' << b->useGravity << ' ';
            writeVec(out, b->linearVelocity);
            writeVec(out, b->angularVelocity);
            out << b->drag << ' ' << b->angularDrag << ' ' << b->isKinematic << ' '
                << b->floatOnRivers << ' ';
        }

        if (auto* c = world.tryGet<Camera>(e)) {
            require(validCamera(*c));
            int target = -1;
            for (std::size_t i = 0; i < entities.size(); ++i) {
                if (entities[i] == c->targetEntity) {
                    target = static_cast<int>(i);
                }
            }
            out << c->active << ' ' << c->orthographic << ' ' << c->fieldOfView << ' '
                << c->nearClip << ' ' << c->farClip << ' ' << c->orthographicSize << ' '
                << c->viewportX << ' ' << c->viewportY << ' ' << c->viewportWidth << ' '
                << c->viewportHeight << ' ' << target << ' ';
            writeVec(out, c->target);
            writeVec(out, c->followOffset);
            out << c->tracking << ' ' << c->following << ' ';
        }
        if (auto* a = world.tryGet<AudioSource>(e)) {
            out << std::quoted(a->clip) << ' ' << a->volume << ' ' << a->pitch << ' ' << a->pan
                << ' ' << a->distance << ' ' << a->looping << ' ' << a->muted << ' '
                << a->playOnStart << ' ' << a->blend << ' ';
        }
        if (auto* listener = world.tryGet<AudioListener>(e)) {
            out << listener->enabled << ' ';
        }
        auto writeLight = [&](const LightSettings& l) {
            require(validLight(l) && world.has<Transform>(e));
            writeVec(out, l.color);
            out << l.intensity << ' ' << l.enabled << ' ' << l.shadows << ' ' << l.range << ' '
                << l.innerAngle << ' ' << l.outerAngle << ' ' << l.shadowDistance << ' '
                << l.shadowBias << ' ' << l.shadowQuality << ' ' << std::quoted(l.cookie) << ' '
                << l.mode << ' ' << std::quoted(l.bake) << ' ' << l.softness << ' ';
        };
        if (auto* l = world.tryGet<DirectionalLight>(e)) {
            writeLight(*l);
        }
        if (auto* l = world.tryGet<PointLight>(e)) {
            writeLight(*l);
        }
        if (auto* l = world.tryGet<SpotLight>(e)) {
            writeLight(*l);
        }
        if (auto* sky = world.tryGet<Skybox>(e)) {
            require(validSkybox(*sky));
            out << sky->type << ' ';
            writeVec(out, sky->color);
            out << sky->enabled << ' ';
            for (const auto* path : {&sky->right,
                                     &sky->left,
                                     &sky->top,
                                     &sky->bottom,
                                     &sky->front,
                                     &sky->back,
                                     &sky->hdr}) {
                out << std::quoted(*path) << ' ';
            }
        }
        if (const auto* sky = world.tryGet<Skybox>(e)) {
            out << std::quoted(sky->cubemap) << ' ' << sky->affectEnvironment << ' '
                << sky->environmentIntensity << ' ' << true << ' ';
        }
        if (const auto* activity = world.tryGet<ObjectActivity>(e)) {
            out << activity->enabled << " ";
        }
        if (const auto* link = world.tryGet<PrefabInstance>(e)) {
            out << std::quoted(link->asset) << ' ';
        }
        if (const auto* c = world.tryGet<CharacterController>(e)) {
            require(c->speed >= 0 && c->sprintMultiplier >= 1 && c->jumpSpeed >= 0 &&
                    c->groundProbe >= 0);
            out << c->speed << ' ' << c->sprintMultiplier << ' ' << c->jumpSpeed << ' '
                << c->groundProbe << ' ' << c->canMove << ' ' << c->canJump << ' ' << c->canSprint
                << ' ';
        }
        if (const auto* f = world.tryGet<FPSCamera>(e)) {
            out << f->isFreecam << ' ' << f->mouseLook << ' ' << f->sensitivity << ' ' << f->speed
                << ' ';
        }
        if (const auto* layer = world.tryGet<ObjectLayer>(e)) {
            require(layer->value >= 0 && layer->value < 32);
            out << layer->value << ' ';
        }
        if (const auto* order = world.tryGet<InspectorOrder>(e)) {
            out << std::quoted(Json(order->types).dump()) << ' ';
        }
        if (const auto* q = world.tryGet<Raycast>(e)) {
            out << q->type << ' ' << q->distance << ' ' << q->radius << ' ' << q->angle << ' '
                << q->samples << ' ';
            writeVec(out, q->offset);
            out << q->layerMask << ' ' << q->includeTriggers << ' ';
        }
        if (const auto* animation = world.tryGet<Animation>(e)) {
            require(animation->clip.empty() ||
                    (materialPathValid(animation->clip) &&
                     std::filesystem::path(animation->clip).extension() == ".leanim"));
            out << std::quoted(animation->clip) << ' ' << animation->loop << ' '
                << animation->playOnStart << ' ';
        }
        if (const auto* particles = world.tryGet<ParticleSystem>(e)) {
            const auto data = Particles::settings(*particles);
            Particles::parse(data);
            out << std::quoted(data.dump()) << ' ';
        }
        if (const auto* laser = world.tryGet<Laser>(e)) {
            const auto data = Lasers::settings(*laser);
            Lasers::parse(data);
            require(world.has<Transform>(e));
            out << std::quoted(data.dump()) << ' ';
        }
        if (const auto* shafts = world.tryGet<LightShafts>(e)) {
            const auto data = Shafts::settings(*shafts);
            Shafts::parse(data);
            require(world.has<Transform>(e));
            out << std::quoted(data.dump()) << ' ';
        }
        if (const auto* terrain = world.tryGet<Terrain>(e)) {
            require(terrain->asset.empty() || Terrains::asset(terrain->asset));
            out << std::quoted(terrain->asset) << ' ';
        }
        if (const auto* c = world.tryGet<CameraEffects>(e)) {
            require(CameraFx::valid(*c));
            out << std::quoted(CameraFx::settings(*c).dump()) << ' ';
        }
        if (const auto* f = world.tryGet<Fog>(e)) {
            require(Fogs::valid(*f));
            out << std::quoted(Fogs::settings(*f).dump()) << ' ';
        }
        if (auto* c = world.tryGet<CloudSystem>(e)) {
            require(Environment::valid(*c));
            out << std::quoted(Environment::settings(*c).dump()) << ' ';
        }
        if (auto* c = world.tryGet<River>(e)) {
            require(Environment::valid(*c));
            out << std::quoted(Environment::settings(*c).dump()) << ' ';
        }
        if (const auto* v = world.tryGet<Vehicle>(e)) {
            require(Vehicles::valid(*v));
            out << std::quoted(Vehicles::settings(*v).dump()) << ' ';
        }
        if (const auto* w = world.tryGet<Water>(e)) {
            require(Environment::valid(*w));
            out << std::quoted(Waters::settings(*w).dump()) << ' ';
        }
        if (const auto* b = world.tryGet<BoneAttachment>(e)) {
            (void)BoneAttachments::parse(BoneAttachments::settings(*b));
            out << std::quoted(BoneAttachments::settings(*b).dump()) << ' '
                << entityIndex(b->source) << ' ';
        }
        if (const auto* c = world.tryGet<TPSCamera>(e)) {
            (void)TPSCameras::parse(TPSCameras::settings(*c));
            out << std::quoted(TPSCameras::settings(*c).dump()) << ' ' << entityIndex(c->target)
                << ' ';
        }
        if (const auto* a = world.tryGet<NavMeshAgent>(e)) {
            (void)Navigation::parseAgent(Navigation::agentSettings(*a));
            out << std::quoted(Navigation::agentSettings(*a).dump()) << ' ';
        }
        if (const auto* o = world.tryGet<NavMeshObstacle>(e)) {
            out << std::quoted(Navigation::obstacleSettings(*o).dump()) << ' ';
        }

        if (const auto* animator = world.tryGet<Animator>(e)) {
            (void)Animators::parse(Animators::settings(*animator));
            out << std::quoted(Animators::settings(*animator).dump()) << ' ';
        }
        if (const auto* canvas = world.tryGet<Canvas>(e)) {
            const auto settings = canvasSettings(*canvas);
            out << settings.at("enabled").get<bool>() << ' '
                << std::quoted(settings.at("rml").get<std::string>()) << ' '
                << std::quoted(settings.at("rcss").get<std::string>()) << ' ';
        }

        if (const auto* d = world.tryGet<Decal>(e)) {
            (void)Decals::parse(Decals::settings(*d));
            require(world.has<Transform>(e));
            out << std::quoted(Decals::settings(*d).dump()) << ' ';
        }
        if (const auto* c = world.tryGet<Recoil>(e)) {
            (void)Recoils::parse(Recoils::settings(*c));
            out << std::quoted(Recoils::settings(*c).dump()) << ' ';
        }
        out << '\n';
    }
    auto text = out.str();
    require(text.size() <= maxBytes);
    return text;
}
struct Loaded {
    World world;
    std::string source, assetDirectory;
    OrbitCamera camera;
    Terrains::EditorSettings terrainEditorSettings;
};
inline void decodeLegacy(const std::string& text, Loaded& result, const Meshes& meshes) {
    require(text.size() <= maxBytes);
    std::istringstream in(text);
    std::string magic;
    int version = 0;
    in >> magic >> version;
    require(magic == "LegacyEngineProject" && (version >= 1 && version <= 41));
    in >> std::quoted(result.source);
    require(result.source.size() <= maxScript && result.source.find('\0') == std::string::npos);
    result.source.clear();
    if (version >= 4) {
        in >> std::quoted(result.assetDirectory);
        require(result.assetDirectory.size() <= 4096 &&
                result.assetDirectory.find('\0') == std::string::npos &&
                !std::filesystem::path(result.assetDirectory).is_absolute());
        for (const auto& part : std::filesystem::path(result.assetDirectory)) {
            require(part != "..");
        }
    }
    auto& camera = result.camera;
    camera.target = readVec(in);
    camera.yaw = number(in);
    camera.pitch = number(in);
    camera.distance = number(in);
    camera.fieldOfView = number(in);
    require(camera.distance > 0 && camera.fieldOfView > 0 && camera.fieldOfView < 3.14f);
    int count = -1;
    in >> count;
    require(bool(in) && count >= 0 && count <= static_cast<int>(maxObjects));
    std::vector<Entity> entities;
    std::vector<int> parents, cameraTargets;
    auto readFields = [&] {
        int size = -1;
        in >> size;
        require(size >= 0 && size <= 64);
        for (int i = 0; i < size; ++i) {
            std::string name, type, text;
            bool boolean = false;
            int target = -1;
            in >> std::quoted(name) >> std::quoted(type) >> std::quoted(text);
            number(in);
            in >> boolean >> target;
            require(bool(in) && name.size() <= 4096 && type.size() <= 4096 && text.size() <= 4096 &&
                    target >= -1 && target < count);
        }
    };
    for (int i = 0; i < count; ++i) {
        std::uint64_t mask = 0;
        int parent = -1;
        in >> mask >> parent;
        require(bool(in) &&
                mask <= (version == 1    ? 31u
                         : version == 2  ? 63u
                         : version < 6   ? 127u
                         : version < 7   ? 255u
                         : version < 9   ? 511u
                         : version < 12  ? 4095u
                         : version < 13  ? 8191u
                         : version < 14  ? 16383u
                         : version < 15  ? 32767u
                         : version < 16  ? 131071u
                         : version < 20  ? 1048575u
                         : version < 22  ? 2097151u
                         : version < 23  ? 4194303u
                         : version < 24  ? 8388607u
                         : version < 25  ? 16777215u
                         : version < 26  ? 33554431u
                         : version < 27  ? 67108863u
                         : version < 28  ? 134217727u
                         : version < 30  ? 536870911u
                         : version < 31  ? 1073741823u
                         : version < 32  ? std::uint64_t(UINT32_MAX)
                         : version < 33  ? 8589934591ull
                         : version < 34  ? 17179869183ull
                         : version < 35  ? 68719476735ull
                         : version < 37  ? 137438953471ull
                         : version >= 39 ? 549755813887ull
                                         : 274877906943ull) &&
                parent >= -1 && parent < count && parent != i);
        const Entity e = result.world.create();
        entities.push_back(e);
        parents.push_back(parent);
        cameraTargets.push_back(-1);
        if (mask & 1) {
            std::string name;
            in >> std::quoted(name);
            require(name.size() <= 4096);
            result.world.add(e, ObjectName{name});
        }
        if (mask & 2) {
            auto t = readTransform(in);
            if (version >= 21) {
                in >> t.isStatic;
            }
            result.world.add(e, t);
        }
        if (mask & 4) {
            int mesh = -1;
            in >> mesh;
            require(mesh >= 0 && mesh < 6);
            MeshRenderer m;
            m.mesh = meshes[mesh];
            m.color = readVec(in);
            in >> m.checkerboard;
            m.specular = number(in);
            if (version >= 11) {
                std::string values;
                in >> std::quoted(m.material) >> m.materialOverrides >> std::quoted(values);
                require(values.size() <= 64 * 1024 && m.materialOverrides <= 255 &&
                        (m.material.empty() || materialAsset(m.material)));
                m.materialValues = parseMaterial(parseJson(values));
            }
            if (version >= 17) {
                in >> std::quoted(m.model);
                require(m.model.empty() ||
                        (materialPathValid(m.model) &&
                         (sourceModelAsset(m.model) ||
                          std::filesystem::path(m.model).extension() == ".mesh" ||
                          std::filesystem::path(m.model).extension() == ".model" ||
                          std::filesystem::path(m.model).extension() == ".lemesh")));
            }
            if (version >= 21) {
                in >> std::quoted(m.lightmap) >> m.lightmapGrid;
                require(
                    m.lightmapGrid >= 0 && m.lightmapGrid <= 2048 &&
                    (m.lightmap.empty() || (materialPathValid(m.lightmap) &&
                                            (AssetManager::extension(m.lightmap) == ".tga" ||
                                             AssetManager::extension(m.lightmap) == ".png" ||
                                             AssetManager::extension(m.lightmap) == ".letex"))));
            }
            if (version >= 38) {
                in >> m.castShadow;
            }
            result.world.add(e, m);
        }
        if (mask & 8) {
            Collider c;
            c.size = readVec(in);
            c.center = readVec(in);
            c.friction = number(in);
            c.bounciness = number(in);
            int shape = -1;
            in >> shape;
            require(shape >= 0 && shape < (version >= 18 ? 5 : 4));
            c.shape = static_cast<ColliderShape>(shape);
            c.radius = number(in);
            c.height = number(in);
            require(c.radius > 0 && c.height >= 0);
            if (version >= 16) {
                in >> c.isTrigger;
            }
            if (version >= 18) {
                in >> std::quoted(c.model);
                require(c.model.empty() ||
                        (materialPathValid(c.model) &&
                         (sourceModelAsset(c.model) ||
                          std::filesystem::path(c.model).extension() == ".mesh" ||
                          std::filesystem::path(c.model).extension() == ".model" ||
                          std::filesystem::path(c.model).extension() == ".lemesh")));
            }
            if (version >= 19) {
                in >> c.meshDetail;
                require(c.meshDetail >= 2 && c.meshDetail <= 15);
            }
            result.world.add(e, c);
        }
        if (mask & 16) {
            RigidBody b;
            b.mass = number(in);
            in >> b.useGravity;
            b.linearVelocity = readVec(in);
            b.angularVelocity = readVec(in);
            if (version >= 16) {
                b.drag = number(in);
                b.angularDrag = number(in);
                in >> b.isKinematic;
            }
            if (version >= 29) {
                in >> b.floatOnRivers;
            }
            require(b.mass >= 0 && b.drag >= 0 && b.angularDrag >= 0);
            result.world.add(e, b);
        }
        if (mask & 32) {
            // Consume retired script data so old project/level/prefab files stay readable.
            auto readPath = [&] {
                std::string path;
                bool enabled = false;
                in >> std::quoted(path) >> enabled;
                require(bool(in) && path.size() <= 4096);
            };
            readPath();
            int extras = 0;
            if (version >= 5) {
                in >> extras;
                require(bool(in) && extras >= 0 && extras <= 63);
                for (int j = 0; j < extras; ++j) {
                    readPath();
                }
            }
            if (version >= 8) {
                readFields();
                for (int j = 0; j < extras; ++j) {
                    readFields();
                }
            }
        }

        if (mask & 64) {
            require((mask & 2) != 0);
            Camera c;
            in >> c.active >> c.orthographic;
            c.fieldOfView = number(in);
            c.nearClip = std::max(.020f, number(in));
            c.farClip = number(in);
            c.orthographicSize = number(in);
            c.viewportX = number(in);
            c.viewportY = number(in);
            c.viewportWidth = number(in);
            c.viewportHeight = number(in);
            in >> cameraTargets.back();
            require(cameraTargets.back() >= -1 && cameraTargets.back() < count &&
                    cameraTargets.back() != i);
            c.target = readVec(in);
            c.followOffset = readVec(in);
            in >> c.tracking >> c.following;
            require(validCamera(c));
            result.world.add(e, c);
        }
        if (mask & 128) {
            AudioSource a;
            in >> std::quoted(a.clip);
            require(a.clip.size() <= 4096 && a.clip.find('\0') == std::string::npos &&
                    !std::filesystem::path(a.clip).is_absolute());
            for (const auto& part : std::filesystem::path(a.clip)) {
                require(part != "..");
            }
            a.volume = number(in);
            a.pitch = number(in);
            a.pan = number(in);
            a.distance = number(in);
            in >> a.looping >> a.muted >> a.playOnStart;
            if (version >= 7) {
                a.blend = number(in);
            }
            require(a.blend >= 0 && a.blend <= 1);
            require(a.volume >= 0 && a.volume <= 1 && a.pitch >= .1f && a.pitch <= 4 &&
                    a.pan >= -1 && a.pan <= 1 && a.distance >= 0);
            result.world.add(e, a);
        }
        if (mask & 256) {
            AudioListener listener;
            in >> listener.enabled;
            result.world.add(e, listener);
        }
        auto readLight = [&](auto light) {
            light.color = readVec(in);
            light.intensity = number(in);
            in >> light.enabled >> light.shadows;
            light.range = number(in);
            light.innerAngle = number(in);
            light.outerAngle = number(in);
            light.shadowDistance = number(in);
            light.shadowBias = number(in);
            if (version >= 10) {
                in >> light.shadowQuality;
            }
            if (version >= 23) {
                in >> std::quoted(light.cookie);
            }
            if (version >= 24) {
                in >> light.mode >> std::quoted(light.bake);
                light.softness = number(in);
                require(materialPathValid(light.bake));
            } else {
                require(mask & 2);
                light.mode = result.world.get<Transform>(e).isStatic ? 1 : 0;
                if (light.mode == 1) {
                    light.bake = "@legacy";
                }
            }
            require(validLight(light) && (mask & 2));
            result.world.add(e, light);
        };
        if (mask & 512) {
            readLight(DirectionalLight{});
        }
        if (mask & 1024) {
            readLight(PointLight{});
        }
        if (mask & 2048) {
            readLight(SpotLight{});
        }
        if (mask & 4096) {
            Skybox sky;
            in >> sky.type;
            sky.color = readVec(in);
            in >> sky.enabled;
            for (auto* path :
                 {&sky.right, &sky.left, &sky.top, &sky.bottom, &sky.front, &sky.back, &sky.hdr}) {
                in >> std::quoted(*path);
            }
            if (version >= 14) {
                in >> std::quoted(sky.cubemap);
            }
            if (version >= 32) {
                in >> sky.affectEnvironment >> sky.environmentIntensity;
            }
            if (version >= 36) {
                in >> sky.hdrCompression;
            }
            sky.hdrCompression = true; // Old serialized flags are consumed for compatibility only.
            require(validSkybox(sky));
            result.world.add(e, sky);
        }
        if (mask & 8192) {
            bool enabled = true;
            in >> enabled;
            result.world.add(e, ObjectActivity{enabled});
        }
        if (mask & 16384) {
            std::string path;
            in >> std::quoted(path);
            require(materialPathValid(path) && AssetManager::extension(path) == ".prefab");
            result.world.add(e, PrefabInstance{path});
        }
        if (mask & 32768) {
            CharacterController c;
            c.speed = number(in);
            c.sprintMultiplier = number(in);
            c.jumpSpeed = number(in);
            c.groundProbe = number(in);
            in >> c.canMove >> c.canJump >> c.canSprint;
            require(c.speed >= 0 && c.sprintMultiplier >= 1 && c.jumpSpeed >= 0 &&
                    c.groundProbe >= 0);
            result.world.add(e, c);
        }
        if (mask & 65536) {
            FPSCamera f;
            in >> f.isFreecam >> f.mouseLook;
            f.sensitivity = number(in);
            f.speed = number(in);
            require(f.sensitivity >= 0 && f.speed >= 0);
            result.world.add(e, f);
        }
        if (mask & 131072) {
            int layer = 0;
            in >> layer;
            require(layer >= 0 && layer < 32);
            result.world.add(e, ObjectLayer{layer});
        }
        if (mask & 262144) {
            std::string text;
            in >> std::quoted(text);
            auto types = parseJson(text).get<std::vector<int>>();
            require(types.size() <= (version >= 41   ? 37u
                                     : version >= 40 ? 36u
                                     : version >= 39 ? 35u
                                     : version >= 37 ? 34u
                                     : version >= 35 ? 33u
                                     : version >= 34 ? 32u
                                     : version >= 33 ? 30u
                                     : version >= 32 ? 29u
                                     : version >= 31 ? 28u
                                     : version >= 30 ? 26u
                                     : version >= 28 ? 25u
                                     : version >= 27 ? 23u
                                     : version >= 26 ? 22u
                                     : version >= 25 ? 21u
                                     : version >= 24 ? 20u
                                     : version >= 23 ? 19u
                                                     : 18u));
            std::vector<int> seen;
            for (int id : types) {
                require(id >= 0 &&
                        id < (version >= 41   ? 37
                              : version >= 40 ? 36
                              : version >= 39 ? 35
                              : version >= 37 ? 34
                              : version >= 35 ? 33
                              : version >= 34 ? 32
                              : version >= 33 ? 30
                              : version >= 32 ? 29
                              : version >= 31 ? 28
                              : version >= 30 ? 26
                              : version >= 28 ? 25
                              : version >= 27 ? 23
                              : version >= 26 ? 22
                              : version >= 25 ? 21
                              : version >= 24 ? 20
                              : version >= 23 ? 19
                                              : 18) &&
                        std::find(seen.begin(), seen.end(), id) == seen.end());
                seen.push_back(id);
            }
            result.world.add(e, InspectorOrder{types});
        }
        if (mask & 524288) {
            Raycast q;
            in >> q.type;
            q.distance = number(in);
            q.radius = number(in);
            q.angle = number(in);
            in >> q.samples;
            q.offset = readVec(in);
            in >> q.layerMask >> q.includeTriggers;
            require(q.type >= 0 && q.type <= 2 && q.distance > 0 && q.radius > 0 && q.angle >= 0 &&
                    q.angle <= 360 && q.samples >= 2 && q.samples <= 181);
            result.world.add(e, q);
        }
        if (mask & 1048576) {
            Animation animation;
            in >> std::quoted(animation.clip) >> animation.loop >> animation.playOnStart;
            require(animation.clip.empty() ||
                    (materialPathValid(animation.clip) &&
                     std::filesystem::path(animation.clip).extension() == ".leanim"));
            result.world.add(e, animation);
        }
        if (mask & 2097152) {
            std::string data;
            in >> std::quoted(data);
            require(data.size() <= 64 * 1024);
            ParticleSystem particles;
            static_cast<ParticleSettings&>(particles) = Particles::parse(parseJson(data));
            result.world.add(e, particles);
        }
        if (mask & 4194304) {
            std::string data;
            in >> std::quoted(data);
            require(data.size() <= 65536 && (mask & 2));
            Laser laser;
            static_cast<LaserSettings&>(laser) = Lasers::parse(parseJson(data));
            result.world.add(e, laser);
        }
        if (mask & 8388608) {
            std::string data;
            in >> std::quoted(data);
            require(data.size() <= 65536 && (mask & 2));
            result.world.add(e, Shafts::parse(parseJson(data)));
        }
        if (mask & 16777216) {
            Terrain t;
            in >> std::quoted(t.asset);
            require(t.asset.empty() || Terrains::asset(t.asset));
            result.world.add(e, t);
        }
        if (mask & 33554432) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, CameraFx::parse(parseJson(text)));
        }
        if (mask & 67108864) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Fogs::parse(parseJson(text)));
        }
        if (mask & 134217728) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Environment::parse<CloudSystem>(parseJson(text)));
        }
        if (mask & 268435456) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Environment::parse<River>(parseJson(text)));
        }
        if (mask & 536870912) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Vehicles::parse(parseJson(text)));
        }
        if (mask & 1073741824u) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Waters::parse(parseJson(text)));
        }
        if (mask & 2147483648u) {
            std::string text;
            int source = -1;
            in >> std::quoted(text) >> source;
            require(text.size() <= 16384 && source >= -1 && source < count);
            auto b = BoneAttachments::parse(parseJson(text));
            b.source = source < 0 ? Entity{} : Entity{unsigned(source), 0};
            result.world.add(e, b);
        }
        if (mask & 4294967296ull) {
            std::string text;
            int target = -1;
            in >> std::quoted(text) >> target;
            require(text.size() <= 16384 && target >= -1 && target < count);
            auto c = TPSCameras::parse(parseJson(text));
            c.target = target < 0 ? Entity{} : Entity{unsigned(target), 0};
            result.world.add(e, c);
        }
        if (mask & 8589934592ull) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Navigation::parseAgent(parseJson(text)));
        }
        if (mask & 17179869184ull) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            result.world.add(e, Navigation::parseObstacle(parseJson(text)));
        }
        if (mask & 34359738368ull) {
            std::string text;
            in >> std::quoted(text);
            require(text.size() <= 16384);
            // Old removed Animator documents used a different settings schema.
            const auto settings = parseJson(text);
            if (settings.contains("controller")) {
                result.world.add(e, Animators::parse(settings));
            }
        }
        if (mask & 68719476736ull) {
            bool enabled = false;
            std::string document, stylesheet;
            in >> enabled >> std::quoted(document) >> std::quoted(stylesheet);
            require(bool(in));
            result.world.add(e, parseCanvas(Json{{"enabled", enabled},
                                                {"rml", std::move(document)},
                                                {"rcss", std::move(stylesheet)}}));
        }
        if (mask & 137438953472ull) {
            std::string data;
            in >> std::quoted(data);
            require(data.size() <= 16384 && (mask & 2));
            result.world.add(e, Decals::parse(parseJson(data)));
        }
        if (mask & 274877906944ull) {
            std::string data;
            in >> std::quoted(data);
            require(data.size() <= 32768);
            result.world.add(e, Recoils::parse(parseJson(data)));
        }
        require(bool(in));
    }
    result.world.each<TPSCamera>([&](Entity, TPSCamera& c) {
        if (c.target != Entity{}) {
            c.target = entities[c.target.index];
        }
    });
    result.world.each<BoneAttachment>([&](Entity, BoneAttachment& b) {
        if (b.source != Entity{}) {
            b.source = entities[b.source.index];
        }
    });

    for (int i = 0; i < count; ++i) {
        if (cameraTargets[i] >= 0) {
            require(result.world.has<Transform>(entities[cameraTargets[i]]));
            result.world.get<Camera>(entities[i]).targetEntity = entities[cameraTargets[i]];
        }
    }
    int activeCount = 0;
    result.world.each<Camera>([&](Entity, Camera& c) {
        if (c.active) {
            ++activeCount;
        }
    });
    require(activeCount <= 1);
    for (int i = 0; i < count; ++i) {
        if (parents[i] >= 0) {
            require(setParent(result.world, entities[i], entities[parents[i]]));
        }
    }
    in >> std::ws;
    require(in.eof());
}
inline std::string encode(World& world,
                          std::string_view source,
                          const OrbitCamera& camera,
                          const Meshes& meshes,
                          std::string_view assetDirectory = {},
                          const Terrains::EditorSettings* terrainEditorSettings = nullptr) {
    auto document = ProjectJson::fromLegacy(encodeLegacy(
        world, source, camera, meshes, assetDirectory.empty() ? "Assets" : assetDirectory));
    const auto entities = persistentEntities(world);
    for (std::size_t i = 0; i < entities.size(); ++i) {
        if (const auto* tag = world.tryGet<ObjectTag>(entities[i])) {
            require(!tag->value.empty() && tag->value.size() <= 64);
            document["objects"][i]["components"]["ObjectTag"] = Json{{"value", tag->value}};
        }
        if (const auto* wind = world.tryGet<Wind>(entities[i])) {
            require(wind->valid());
            document["objects"][i]["components"]["Wind"] = Winds::settings(*wind);
        }
        if (const auto* t = world.tryGet<Timer>(entities[i])) {
            require(t->valid());
            document["objects"][i]["components"]["Timer"] = Json{{"duration", t->duration},
                                                                 {"enabled", t->enabled},
                                                                 {"loop", t->loop},
                                                                 {"autoStart", t->autoStart}};
        }
        if (world.has<PrefabMember>(entities[i])) {
            document["objects"][i]["components"]["PrefabMember"] = Json::object();
        }
        auto writeLOD = [&](const char* name, const LightSettings* light) {
            if (light) {
                auto& j = document["objects"][i]["components"][name];
                j["lodEnabled"] = light->lodEnabled;
                j["lodDistance"] = light->lodDistance;
                j["lodShadowDistance"] = light->lodShadowDistance;
            }
        };
        writeLOD("PointLight", world.tryGet<PointLight>(entities[i]));
        writeLOD("SpotLight", world.tryGet<SpotLight>(entities[i]));
        if (const auto* scripts = world.tryGet<LuauScript>(entities[i])) {
            require(scripts->additional.size() < 64);
            auto& serialized = document["objects"][i]["components"]["LuauScript"];
            serialized = Json::array();
            for (const auto* script : scriptSlots(*scripts)) {
                require(script->path.empty() ||
                        (script->path.size() <= 4096 && materialPathValid(script->path) &&
                         (AssetManager::extension(script->path) == ".luau" ||
                          AssetManager::extension(script->path) == ".lua" ||
                          AssetManager::extension(script->path) == ".ls")));
                serialized.push_back(Json{{"path", script->path}, {"enabled", script->enabled}});
                auto& fields = serialized.back()["fields"];
                fields = Json::object();
                require(script->fields.size() <= 128);
                for (const auto& entry : script->fields) {
                    // C++17 lambdas cannot capture structured-binding names.
                    const auto& name = entry.first;
                    const auto& field = entry.second;
                    require(!name.empty() && name.size() <= 128 && name != "self");
                    std::visit(
                        [&](const auto& v) {
                            using T = std::decay_t<decltype(v)>;
                            Json value;
                            if constexpr (std::is_same_v<T, ScriptReference>) {
                                require(!v.type.empty() && v.type.size() <= 128);
                                auto target = std::find(entities.begin(), entities.end(), v.entity);
                                value = Json{{"component", v.type},
                                             {"object",
                                              target == entities.end()
                                                  ? -1
                                                  : int(target - entities.begin())}};
                            } else if constexpr (std::is_same_v<T, Vec3>) {
                                require(std::isfinite(v.x) && std::isfinite(v.y) &&
                                        std::isfinite(v.z));
                                value = Json::array({v.x, v.y, v.z});
                            } else {
                                if constexpr (std::is_same_v<T, std::string>) {
                                    require(v.size() <= 4096);
                                } else if constexpr (std::is_same_v<T, float>) {
                                    require(std::isfinite(v));
                                }
                                value = v;
                            }
                            fields[name] = Json{{"type", field.index()}, {"value", value}};
                        },
                        field);
                }
            }
        }
        if (const auto* ui = world.tryGet<GameplayUI>(entities[i])) {
            document["objects"][i]["components"]["GameplayUI"] = gameplayUISettings(*ui);
        }
        if (const auto* canvas = world.tryGet<Canvas>(entities[i])) {
            auto& components = document["objects"][i]["components"];
            components.erase("__removedOverlay");
            components["Canvas"] = canvasSettings(*canvas);
        }
    }
    // Preserve explicit prefab membership in editors that understand this version.
    if (document["objects"].size() && std::any_of(entities.begin(), entities.end(), [&](Entity e) {
            return world.has<PrefabMember>(e);
        })) {
        document["version"] = 30;
    }
    if (std::any_of(
            entities.begin(), entities.end(), [&](Entity e) { return world.has<Timer>(e); })) {
        document["version"] = 31;
    }
    if (std::any_of(
            entities.begin(), entities.end(), [&](Entity e) { return world.has<ObjectTag>(e); })) {
        document["version"] = 32;
    }
    if (std::any_of(
            entities.begin(), entities.end(), [&](Entity e) { return world.has<LuauScript>(e); })) {
        document["version"] = 33;
    }
    if (std::any_of(entities.begin(), entities.end(), [&](Entity e) {
            return world.has<PointLight>(e) || world.has<SpotLight>(e);
        })) {
        document["version"] = 34;
    }
    if (std::any_of(
            entities.begin(), entities.end(), [&](Entity e) { return world.has<Wind>(e); })) {
        document["version"] = 35;
    }
    if (terrainEditorSettings) {
        document["terrainEditorSettings"] = encodeTerrainEditorSettings(*terrainEditorSettings);
        document["version"] = 36;
    }
    if (std::any_of(entities.begin(), entities.end(), [&](Entity entity) {
            const auto* ui = world.tryGet<GameplayUI>(entity);
            return ui && std::any_of(ui->elements.begin(), ui->elements.end(), [](const auto& item) {
                       return !item.imagePath.empty();
                   });
        })) {
        document["version"] = 37;
    }
    if (std::any_of(entities.begin(), entities.end(), [&](Entity entity) {
            return world.has<Canvas>(entity);
        })) {
        document["version"] = 38;
    }
    auto text = document.dump(2);
    require(text.size() <= maxBytes);
    return text;
}
inline void decode(const std::string& text, Loaded& result, const Meshes& meshes) {
    result.terrainEditorSettings = {};
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first != text.npos && text[first] == '{') {
        require(text.size() <= maxBytes);
        const auto document = parseJson(text);
        decodeLegacy(ProjectJson::toLegacy(document), result, meshes);
        result.terrainEditorSettings =
            document.contains("terrainEditorSettings")
                ? decodeTerrainEditorSettings(document.at("terrainEditorSettings"))
                : Terrains::EditorSettings{};
        const auto entities = result.world.entities();
        const auto& objects = document.at("objects");
        require(objects.size() == entities.size());
        for (std::size_t i = 0; i < entities.size(); ++i) {
            const auto& components = objects[i].at("components");
            if (components.contains("ObjectTag")) {
                const auto tag = components.at("ObjectTag").at("value").get<std::string>();
                require(!tag.empty() && tag.size() <= 64);
                result.world.add(entities[i], ObjectTag{tag});
            }
            if (components.contains("Wind")) {
                result.world.add(entities[i], Winds::parse(components.at("Wind")));
            }
            if (components.contains("Timer")) {
                const auto& data = components.at("Timer");
                Timer t;
                t.duration = data.at("duration").get<float>();
                t.enabled = data.at("enabled").get<bool>();
                t.loop = data.at("loop").get<bool>();
                t.autoStart = data.at("autoStart").get<bool>();
                require(t.valid());
                result.world.add(entities[i], t);
            }
            if (components.contains("PrefabMember")) {
                require(components.at("PrefabMember").is_object());
                result.world.add(entities[i], PrefabMember{});
            }
            auto readLOD = [&](const char* name, LightSettings* light) {
                if (light) {
                    const auto& j = components.at(name);
                    light->lodEnabled = j.value("lodEnabled", true);
                    light->lodDistance = j.value("lodDistance", 100.f);
                    light->lodShadowDistance = j.value("lodShadowDistance", 50.f);
                    require(validLight(*light));
                }
            };
            readLOD("PointLight", result.world.tryGet<PointLight>(entities[i]));
            readLOD("SpotLight", result.world.tryGet<SpotLight>(entities[i]));
            if (components.contains("LuauScript")) {
                const auto& stored = components.at("LuauScript");
                const Json attachments = stored.is_array() ? stored : Json::array({stored});
                require(!attachments.empty() && attachments.size() <= 64);
                LuauScript scripts;
                std::set<std::string> names;
                for (const auto& value : attachments) {
                    LuauScript script{value.at("path").get<std::string>(),
                                      value.value("enabled", true)};
                    require(script.path.empty() ||
                            (script.path.size() <= 4096 && materialPathValid(script.path) &&
                             (AssetManager::extension(script.path) == ".luau" ||
                              AssetManager::extension(script.path) == ".lua" ||
                              AssetManager::extension(script.path) == ".ls")));
                    if (value.contains("fields")) {
                        const auto& fields = value.at("fields");
                        require(fields.is_object() && fields.size() <= 128);
                        for (auto it = fields.begin(); it != fields.end(); ++it) {
                            require(!it.key().empty() && it.key().size() <= 128 &&
                                    it.key() != "self");
                            const auto& v = it.value().at("value");
                            ScriptField field;
                            switch (it.value().at("type").get<int>()) {
                            case 0:
                                field = v.get<bool>();
                                break;
                            case 1:
                                field = v.get<int>();
                                break;
                            case 2: {
                                auto f = v.get<float>();
                                require(std::isfinite(f));
                                field = f;
                                break;
                            }
                            case 3: {
                                auto text = v.get<std::string>();
                                require(text.size() <= 4096);
                                field = std::move(text);
                                break;
                            }
                            case 4: {
                                require(v.is_array() && v.size() == 3);
                                Vec3 p{v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
                                require(std::isfinite(p.x) && std::isfinite(p.y) &&
                                        std::isfinite(p.z));
                                field = p;
                                break;
                            }
                            case 5: {
                                auto type = v.at("component").get<std::string>();
                                auto target = v.at("object").get<int>();
                                require(!type.empty() && type.size() <= 128 && target >= -1 &&
                                        (target < 0 || std::size_t(target) < entities.size()));
                                field = ScriptReference{
                                    type, target < 0 ? Entity{} : entities[std::size_t(target)]};
                                break;
                            }
                            default:
                                require(false);
                            }
                            script.fields.emplace(it.key(), std::move(field));
                        }
                    }
                    if (!script.path.empty()) {
                        require(names.insert(std::filesystem::path(script.path).stem().string())
                                    .second);
                    }
                    if (&value == &attachments.front()) {
                        static_cast<ScriptAttachment&>(scripts) =
                            std::move(static_cast<ScriptAttachment&>(script));
                    } else {
                        scripts.additional.push_back(
                            std::move(static_cast<ScriptAttachment&>(script)));
                    }
                }
                result.world.add(entities[i], std::move(scripts));
            }
            if (components.contains("GameplayUI")) {
                result.world.add(entities[i], parseGameplayUI(components.at("GameplayUI")));
            }
            if (components.contains("Canvas")) {
                result.world.add(entities[i], parseCanvas(components.at("Canvas")));
            }
        }
    } else {
        decodeLegacy(text, result, meshes);
    }
}
// User-authored JSON can contain invalid property values. Keep save/export
// validation strict; recovery is an explicit load-only operation.
inline void decodeForLoad(const std::string& text, Loaded& result, const Meshes& meshes) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos || text[first] != '{') {
        decode(text, result, meshes);
        return;
    }
    require(text.size() <= maxBytes);
    auto document = parseJson(text);
    // Validate the document envelope before attempting property repair.
    require(document.is_object() && document.at("format") == "LegacyEngine" &&
            document.at("version").is_number_integer() && document.at("version").get<int>() >= 9 &&
            document.at("version").get<int>() <= 38 && document.at("objects").is_array() &&
            document.at("objects").size() <= maxObjects);
    auto tryDecode = [&](const Json& candidate, Loaded& target) {
        try {
            decode(candidate.dump(), target, meshes);
            return true;
        } catch (const Json::exception&) {
            return false;
        } catch (const std::runtime_error&) {
            return false;
        }
    };
    auto publish = [&](Loaded& loaded) {
        result.world.adopt(std::move(loaded.world));
        result.source = std::move(loaded.source);
        result.assetDirectory = std::move(loaded.assetDirectory);
        result.camera = loaded.camera;
        result.terrainEditorSettings = loaded.terrainEditorSettings;
    };
    {
        Loaded complete;
        if (tryDecode(document, complete)) {
            publish(complete);
            return;
        }
    }
    World emptyWorld;
    auto baseline = parseJson(encode(emptyWorld, "", OrbitCamera{}, meshes));
    // Probe properties against the real decoder, not a second range validator.
    // Reset mistyped scalar/vector fields first. Values which remain invalid
    // (e.g. a zero-sized collider) result in a null/absent component.
    auto scalar = [](Json value, char type) -> Json {
        if (type == 's') {
            return value.is_string() && value.get_ref<const std::string&>().size() <= 4096 &&
                           value.get_ref<const std::string&>().find('\0') == std::string::npos
                       ? value
                       : Json("");
        }
        if (type == 'b') {
            return value.is_boolean() ? value : Json(false);
        }
        if (type == 'j') {
            return value;
        }
        if (!value.is_number() || !std::isfinite(value.get<double>()) ||
            std::abs(value.get<double>()) > 1e6 ||
            ((type == 'i' || type == 'u') && !value.is_number_integer()) ||
            (type == 'u' && value.get<double>() < 0)) {
            return Json(0);
        }
        return value;
    };
    for (auto& object : document["objects"]) {
        require(object.is_object() && object.contains("components") &&
                object["components"].is_object());
        auto& components = object["components"];
        for (const auto& schema : ProjectJson::components) {
            if (!components.contains(schema.first) || !components[schema.first].is_object()) {
                continue;
            }
            auto& component = components[schema.first];
            for (const auto& field : schema.second) {
                if (!component.contains(field.name)) {
                    continue; // Preserve supported migration defaults.
                }
                auto& value = component[field.name];
                if (field.count == 1) {
                    value = scalar(value, field.type);
                } else if (!value.is_array() || value.size() != std::size_t(field.count)) {
                    value = Json::array();
                    for (int i = 0; i < field.count; ++i) {
                        value.push_back(0);
                    }
                } else {
                    for (auto& item : value) {
                        item = scalar(item, field.type);
                    }
                }
            }
        }
        for (auto it = components.begin(); it != components.end();) {
            auto probe = baseline;
            auto value = it.value();
            // Cross-object script references are valid in the real scene. Probe
            // their property types with null targets, not out-of-range IDs.
            if (it.key() == "LuauScript") {
                auto clearReferences = [](Json& script) {
                    if (!script.is_object() || !script.contains("fields") ||
                        !script["fields"].is_object()) {
                        return;
                    }
                    for (auto& field : script["fields"].items()) {
                        if (field.value().is_object() && field.value().value("type", -1) == 5 &&
                            field.value().contains("value") && field.value()["value"].is_object()) {
                            field.value()["value"]["object"] = -1;
                        }
                    }
                };
                if (value.is_array()) {
                    for (auto& script : value) {
                        clearReferences(script);
                    }
                } else {
                    clearReferences(value);
                }
            }
            probe["objects"] =
                Json::array({Json{{"parent", -1}, {"components", Json{{it.key(), value}}}}});
            Loaded checked;
            if (!tryDecode(probe, checked)) {
                it = components.erase(it);
            } else {
                ++it;
            }
        }
    }
    auto cameraProbe = baseline;
    if (document.contains("editorCamera")) {
        cameraProbe["editorCamera"] = document["editorCamera"];
    }
    Loaded cameraCheck;
    if (!tryDecode(cameraProbe, cameraCheck)) {
        document["editorCamera"] = baseline["editorCamera"];
    }
    Loaded recovered;
    decode(document.dump(), recovered, meshes);
    publish(recovered);
}
inline bool save(const std::string& path,
                 World& world,
                 std::string_view source,
                 const OrbitCamera& camera,
                 const Meshes& meshes,
                 std::string& error,
                 const Terrains::EditorSettings* terrainEditorSettings = nullptr) {
    std::filesystem::path temporary;
    try {
        auto text = encode(world, source, camera, meshes, "Assets", terrainEditorSettings);
        Loaded check;
        decode(text, check, meshes); // Never replace a project with invalid values.
        auto document = parseJson(text);
        const auto settingsPath =
            std::filesystem::absolute(path).parent_path() / "Settings" / "ProjectSettings.json";
        writeJsonFile(settingsPath,
                      Json{{"version", 1}, {"editorCamera", document.at("editorCamera")}});
        document.erase("editorCamera");
        document["projectSettings"] = "Settings/ProjectSettings.json";
        text = document.dump(2);
        temporary = path + ".tmp-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            throw std::runtime_error("Could not create project file");
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (!out) {
            throw std::runtime_error("Could not write project file");
        }
        std::filesystem::rename(temporary, path);
        error.clear();
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        if (!temporary.empty()) {
            std::error_code ec;
            std::filesystem::remove(temporary, ec);
        }
        return false;
    }
}
// Repair only absent references. Permission, parse, authentication and unsafe-path
// errors must not be disguised as missing assets. No source files are modified.
inline bool missingAsset(const AssetManager& assets, const std::string& path) {
    if (path.empty()) {
        return false;
    }
    try {
        const auto resolved = assets.resolve(path);
        if (!std::filesystem::exists(assetContainerPath(resolved))) {
            return true;
        }
        if (embeddedAsset(path) && !sourceModelAsset(path)) {
            // Baked members are cheap to inspect. Source-model member lookup
            // requires a full source-model decode and all sidecars; it must not become
            // a prerequisite for opening an editable project.
            const auto container = readModelContainer(assetContainerPath(resolved));
            return !container->contains("embeddedAssets") ||
                   !container->at("embeddedAssets").contains(embeddedAssetName(path));
        }
        return false;
    } catch (const std::filesystem::filesystem_error& error) {
        // Importing a present container can still encounter a removed sidecar.
        // Do not disguise permission, invalid-path or other I/O errors.
        if (error.code() == std::errc::no_such_file_or_directory ||
            error.code() == std::errc::not_a_directory) {
            return true;
        }
        throw;
    }
}
inline void pruneMissingAssets(World& world, const AssetManager& assets) {
    auto clear = [&](std::string& path) {
        if (missingAsset(assets, path)) {
            path.clear();
        }
    };
    auto removeMissing = [&](auto* type, auto path) {
        using Component = std::remove_pointer_t<decltype(type)>;
        std::vector<Entity> removed;
        world.each<Component>([&](Entity e, const Component& value) {
            if (missingAsset(assets, path(value))) {
                removed.push_back(e);
            }
        });
        for (auto e : removed) {
            world.remove<Component>(e);
        }
    };
    // Keep the entity/hierarchy, but do not turn a missing model into a primitive.
    std::vector<Entity> orphanedMeshColliders;
    world.each<MeshRenderer>([&](Entity e, const MeshRenderer& v) {
        if (missingAsset(assets, v.model)) {
            if (const auto* c = world.tryGet<Collider>(e);
                c && c->shape == ColliderShape::Mesh && c->model.empty()) {
                orphanedMeshColliders.push_back(e);
            }
        }
    });
    for (auto e : orphanedMeshColliders) {
        world.remove<Collider>(e);
    }
    removeMissing(static_cast<MeshRenderer*>(nullptr),
                  [](const MeshRenderer& v) { return v.model; });
    removeMissing(static_cast<Collider*>(nullptr), [](const Collider& v) { return v.model; });
    removeMissing(static_cast<Terrain*>(nullptr), [](const Terrain& v) { return v.asset; });
    removeMissing(static_cast<PrefabInstance*>(nullptr),
                  [](const PrefabInstance& v) { return v.asset; });
    std::vector<Entity> emptyScripts;
    world.each<LuauScript>([&](Entity e, LuauScript& scripts) {
        for (std::size_t n = scripts.additional.size(); n > 0; --n) {
            if (missingAsset(assets, scripts.additional[n - 1].path)) {
                scripts.additional.erase(scripts.additional.begin() + n - 1);
            }
        }
        if (missingAsset(assets, scripts.path)) {
            if (scripts.additional.empty()) {
                emptyScripts.push_back(e);
            } else {
                static_cast<ScriptAttachment&>(scripts) = std::move(scripts.additional.front());
                scripts.additional.erase(scripts.additional.begin());
            }
        }
    });
    for (auto e : emptyScripts) {
        world.remove<LuauScript>(e);
    }
    removeMissing(static_cast<Animation*>(nullptr), [](const Animation& v) { return v.clip; });
    removeMissing(static_cast<Animator*>(nullptr), [](const Animator& v) { return v.controller; });
    removeMissing(static_cast<AudioSource*>(nullptr), [](const AudioSource& v) { return v.clip; });
    world.each<MeshRenderer>([&](Entity, MeshRenderer& v) {
        clear(v.material);
        clear(v.lightmap);
        clear(v.materialValues.texture);
        clear(v.materialValues.normalMap);
    });
    world.each<ParticleSystem>([&](Entity, ParticleSystem& v) { clear(v.texture); });
    world.each<Decal>([&](Entity, Decal& v) { clear(v.texture); });
    world.each<LightShafts>([&](Entity, LightShafts& v) {
        clear(v.texture);
        if (v.texture.empty()) {
            v.useBakedTexture = false;
        }
    });
    world.each<Water>([&](Entity, Water& v) { clear(v.mesh); });
    world.each<Canvas>([&](Entity, Canvas& canvas) {
        clear(canvas.rml);
        clear(canvas.rcss);
    });
    auto clearLight = [&](LightSettings& light) {
        clear(light.cookie);
        if (!light.bake.empty() && light.bake != "@legacy") {
            clear(light.bake);
        }
    };
    world.each<DirectionalLight>([&](Entity, DirectionalLight& v) { clearLight(v); });
    world.each<PointLight>([&](Entity, PointLight& v) { clearLight(v); });
    world.each<SpotLight>([&](Entity, SpotLight& v) { clearLight(v); });
    world.each<Terrain>([&](Entity, Terrain& t) {
        if (!t.data) {
            return;
        }
        bool changed = false;
        auto clean = [&](std::string& reference) {
            if (missingAsset(assets, reference)) {
                reference.clear();
                changed = true;
            }
        };
        clean(t.data->lightmap);
        for (auto& layer : t.data->layers) {
            clean(layer.material);
            clean(layer.texture);
            clean(layer.normalMap);
        }
        for (auto& prototype : t.data->grassTypes) {
            clean(prototype.asset);
        }
        for (auto& prototype : t.data->treeTypes) {
            clean(prototype.asset);
        }
        if (changed) {
            // SaveAll will persist repaired terrain assignments on explicit save.
            // Material-only repairs need not invalidate height/collider geometry.
            t.data->revision = Terrains::nextRevision();
        }
    });
    world.each<Skybox>([&](Entity, Skybox& v) {
        clear(v.right);
        clear(v.left);
        clear(v.top);
        clear(v.bottom);
        clear(v.front);
        clear(v.back);
        clear(v.hdr);
        clear(v.cubemap);
    });
}
inline bool load(const std::string& path,
                 World& world,
                 std::string& source,
                 OrbitCamera& camera,
                 const Meshes& meshes,
                 std::string& error,
                 std::string* assetDirectory = nullptr,
                 Terrains::EditorSettings* terrainEditorSettings = nullptr) {
    try {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
            throw std::runtime_error("Could not open project file");
        }
        in.seekg(0, std::ios::end);
        auto size = in.tellg();
        require(size >= 0 && size <= static_cast<std::streamoff>(maxBytes));
        in.seekg(0);
        std::string text(static_cast<std::size_t>(size), '\0');
        in.read(text.data(), size);
        require(bool(in));
        Loaded loaded;
        if (text.find_first_not_of(" \t\r\n") != text.npos &&
            text[text.find_first_not_of(" \t\r\n")] == '{') {
            auto document = parseJson(text);
            if (document.contains("projectSettings")) {
                require(document.at("projectSettings") == "Settings/ProjectSettings.json");
                const auto settingsPath = std::filesystem::absolute(path).parent_path() /
                                          "Settings" / "ProjectSettings.json";
                if (std::filesystem::exists(settingsPath)) {
                    const auto settings = readJsonFile(settingsPath, 64 * 1024);
                    require(settings.at("version") == 1);
                    document["editorCamera"] = settings.at("editorCamera");
                } else {
                    // Optional external editor state must not prevent scene load.
                    document.erase("projectSettings");
                    if (!document.contains("editorCamera")) {
                        World empty;
                        document["editorCamera"] =
                            parseJson(encode(empty, "", OrbitCamera{}, meshes))["editorCamera"];
                    }
                }
            }
            // Use the complete decoder after restoring external settings. The
            // legacy bridge omits JSON-only components such as LuauScript.
            decodeForLoad(document.dump(), loaded, meshes);
        } else {
            decodeForLoad(text, loaded, meshes);
        }
        world.adopt(std::move(loaded.world));
        source = std::move(loaded.source);
        camera = loaded.camera;
        if (assetDirectory) {
            *assetDirectory = std::move(loaded.assetDirectory);
        }
        if (terrainEditorSettings) {
            *terrainEditorSettings = loaded.terrainEditorSettings;
        }
        error.clear();
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}
} // namespace ProjectIO
