#pragma once
#include "animation/animation_clip.hpp"
#include "animation/animator_controller.hpp"
#include "animation/bone_attachment_system.hpp"
#include "assets/cubemap.hpp"
#include "assets/texture_preview.hpp"
#include "audio/audio_clip.hpp"
#include "editor/animator_requests.hpp"
#include "editor/asset_picker.hpp"
#include "editor/asset_preview_ui.hpp"
#include "editor/component_clipboard.hpp"
#include "editor/editor_help.hpp"
#include "editor/editor_layout.hpp"
#include "editor/level_objects.hpp"
#include "editor/reference_picker.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/transform_edit.hpp"
#include "editor/value_context.hpp"
#include "effects/laser_io.hpp"
#include "effects/light_shafts_io.hpp"
#include "materials/material_io.hpp"
#include "models/mesh_lod.hpp"
#include "models/model_asset.hpp"
#include "particles/particle_io.hpp"
#include "project/layers.hpp"
#include "project/tags.hpp"
#include "scene/scene_camera.hpp"
#include "scripting/luau_exports.hpp"
#include "scripting/luau_runtime.hpp"
#include <set>

#include <ImGuizmo.h>
#include <SDL3/SDL_log.h>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <imgui_internal.h>
#include <map>

struct ScriptInspectorCache {
    std::map<std::string, ScriptField> declarations;
    std::map<std::string, std::string> assetTypes;
    std::string path, error;
    std::filesystem::file_time_type stamp{};
    std::uintmax_t bytes = 0;
    std::chrono::steady_clock::time_point checked{};
};
inline std::map<std::string, ScriptInspectorCache> scriptInspectorCaches;
inline std::string inspectorScriptEditRequest;
inline std::function<void()> inspectorTerrainControls;
inline bool compatibleScriptField(const ScriptField& a, const ScriptField& b) {
    if (a.index() != b.index()) {
        return false;
    }
    if (const auto* reference = std::get_if<ScriptReference>(&a)) {
        return reference->type == std::get<ScriptReference>(b).type;
    }
    return true;
}
inline bool sameScriptField(const ScriptField& a, const ScriptField& b) {
    if (a.index() != b.index()) {
        return false;
    }
    return std::visit(
        [&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            const auto& other = std::get<T>(b);
            if constexpr (std::is_same_v<T, ScriptReference>) {
                return value.type == other.type && value.entity == other.entity;
            } else {
                return value == other;
            }
        },
        a);
}

// Keep file I/O and declaration parsing out of the per-frame Inspector path.
// Cache declarations, never field values: Inspector edits and undo remain authoritative.
// Keep native filesystem diagnostics (including absolute host paths) out of UI.
inline std::string inspectorError(const std::exception& error) {
    if (dynamic_cast<const std::bad_alloc*>(&error)) {
        return "Not enough memory for this asset. Close unused previews, reduce model size, "
               "or review the document/mesh/total memory limits.";
    }
    const std::string message = error.what();
    if (dynamic_cast<const std::filesystem::filesystem_error*>(&error) ||
        message.find("filesystem error") != message.npos ||
        message.find("filesystem_error") != message.npos) {
        return "Asset unavailable. Check its assignment in the asset picker.";
    }
    return error.what();
}

inline void drawWaterSettings(River& r) {
    EditorValues::Combo("Water shader",
                        &r.shaderStyle,
                        "Classic\0Clear\0Ocean\0Lake\0Rapids\0Tropical\0Marsh\0Industrial canal\0");
    EditorValues::SliderFloat("Wave height", &r.waveHeight, 0, 3);
    EditorValues::DragFloat(
        "Wave length", &r.waveLength, .1f, .1f, 100, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    EditorValues::SliderFloat("Wave speed", &r.waveSpeed, 0, 10);
}
inline bool editVector(const char* label,
                       Vec3& value,
                       float speed = 0.05f,
                       float minimum = -1000000,
                       float maximum = 1000000,
                       Vec3 fallbackReset = {}) {
    const auto reset = EditorValues::defaultValue(&value, fallbackReset);
    const auto* oldEdited = EditorValues::editedObject;
    const auto* oldDefault = EditorValues::defaultObject;
    const auto oldSize = EditorValues::defaultObjectSize;
    ImGui::PushID(label);
    float v[]{value.x, value.y, value.z};
    const float resetValues[]{reset.x, reset.y, reset.z};
    EditorValues::setDefaultObject(v, resetValues, sizeof(v));
    bool changed = false;
    const char* axes[]{"X", "Y", "Z"};
    const float available = std::max(1.f, ImGui::GetContentRegionAvail().x);
    const bool narrow =
        available < 3.f * (ImGui::GetFrameHeight() * 3.5f + ImGui::GetStyle().ItemSpacing.x);
    ImGui::TextUnformatted(label);
    changed |= EditorValues::context(v, 3, minimum, maximum, "Vector values");
    if (ImGui::BeginTable("##Vector",
                          narrow ? 2 : 3,
                          ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings,
                          ImVec2(available, 0))) {
        if (narrow) {
            ImGui::TableSetupColumn(
                "Axis", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("X").x);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch);
        }
        for (int i = 0; i < 3; ++i) {
            if (narrow || i == 0) {
                ImGui::TableNextRow();
            }
            ImGui::TableSetColumnIndex(narrow ? 0 : i);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(axes[i]);
            if (narrow) {
                ImGui::TableSetColumnIndex(1);
            } else {
                ImGui::SameLine();
            }
            ImGui::PushID(i);
            ImGui::SetNextItemWidth(-1.f);
            changed |= EditorValues::DragFloat(
                "##axis", &v[i], speed, minimum, maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
    EditorValues::setDefaultObject(oldEdited, oldDefault, oldSize);
    if (!changed) {
        return false;
    }
    for (float n : v) {
        if (!std::isfinite(n)) {
            return false;
        }
    }
    value = {v[0], v[1], v[2]};
    return true;
}
inline void drawParticleSettings(ParticleSystem& p, const AssetManager* assets) {
    static std::string error;
    if (ImGui::BeginCombo("Preset", "Select preset...")) {
        for (int i = 0; i < particlePresetCount; ++i) {
            if (ImGui::Selectable(particlePresetNames[i])) {
                try {
                    applyParticlePreset(p, i);
                    error.clear();
                } catch (const std::exception& e) {
                    error = inspectorError(e);
                }
            }
        }
        ImGui::EndCombo();
    }
    Json edited = Particles::settings(p);
    const Json particleDefaults = Particles::settings(ParticleSystem{});
    bool changed = false;
    auto fields = [&](const char* group, std::initializer_list<const char*> names) {
        if (!ImGui::TreeNodeEx(group, ImGuiTreeNodeFlags_DefaultOpen)) {
            return;
        }
        for (const auto* name : names) {
            ImGui::PushID(name);
            std::string label;
            for (const char* c = name; *c; ++c) {
                if (c != name && std::isupper(static_cast<unsigned char>(*c))) {
                    label += ' ';
                }
                label += *c;
            }
            if (!label.empty()) {
                label[0] = char(std::toupper(static_cast<unsigned char>(label[0])));
            }
            const char* caption = label.c_str();
            auto& value = edited[name];
            if (value.is_boolean()) {
                bool b = value.get<bool>();
                const bool reset = particleDefaults.at(name).get<bool>();
                EditorValues::setDefaultObject(&b, &reset, sizeof(b));
                if (EditorValues::Checkbox(caption, &b)) {
                    value = b;
                    changed = true;
                }
            } else if (value.is_array()) {
                Vec3 v{value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
                const auto& defaults = particleDefaults.at(name);
                Vec3 reset{
                    defaults[0].get<float>(), defaults[1].get<float>(), defaults[2].get<float>()};
                EditorValues::setDefaultObject(&v, &reset, sizeof(v));
                const bool color = std::strstr(name, "Color") || !std::strcmp(name, "color");
                if (color ? EditorValues::ColorEdit3(caption, &v.x) : editVector(caption, v)) {
                    value = Json::array({v.x, v.y, v.z});
                    changed = true;
                }
            } else if (value.is_number_integer()) {
                int v = value.get<int>();
                const int reset = particleDefaults.at(name).get<int>();
                EditorValues::setDefaultObject(&v, &reset, sizeof(v));
                bool edit = false;
                if (!std::strcmp(name, "shape")) {
                    edit = EditorValues::Combo(caption, &v, "Point\0Box\0Sphere\0Cone\0");
                } else if (!std::strcmp(name, "blend")) {
                    edit = EditorValues::Combo(caption, &v, "Alpha\0Additive\0");
                } else if (!std::strcmp(name, "sprite")) {
                    edit = EditorValues::Combo(caption, &v, "Fire\0Smoke\0Sparkles\0");
                } else {
                    edit = EditorValues::InputInt(caption, &v);
                }
                if (edit) {
                    value = v;
                    changed = true;
                }
            } else if (value.is_number()) {
                float f = value.get<float>();
                const float reset = particleDefaults.at(name).get<float>();
                EditorValues::setDefaultObject(&f, &reset, sizeof(f));
                if (EditorValues::DragFloat(caption, &f, .02f)) {
                    value = f;
                    changed = true;
                }
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    };
    fields("Emission",
           {"playOnAwake",
            "loop",
            "duration",
            "startDelay",
            "rate",
            "burstCount",
            "maxParticles",
            "seed"});
    fields("Shape and motion",
           {"shape",
            "radius",
            "boxSize",
            "coneAngle",
            "direction",
            "localSpace",
            "speedMin",
            "speedMax",
            "velocity",
            "gravity",
            "drag"});
    fields("Physics", {"collision", "restitution", "collisionFriction"});
    fields("Appearance",
           {"lifetimeMin",
            "lifetimeMax",
            "sizeMin",
            "sizeMax",
            "endSize",
            "color",
            "endColor",
            "alpha",
            "endAlpha",
            "rotationMin",
            "rotationMax",
            "angularVelocity",
            "blend",
            "sprite"});
    fields("Texture animation", {"useSpriteSheet"});
    ImGui::BeginDisabled(!edited["useSpriteSheet"].get<bool>());
    fields("Sprite sheet", {"sheetColumns", "sheetRows", "frameRate"});
    ImGui::EndDisabled();
    std::string texture = p.texture;
    if (assetPicker("Texture override", texture, assets, [](const std::string& path) {
            return materialTexturePath(path);
        })) {
        edited["texture"] = texture;
        changed = true;
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const auto* drop = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            const std::string path = static_cast<const char*>(drop->Data);
            if (materialTexturePath(path)) {
                edited["texture"] = path;
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (changed) {
        try {
            const auto settings = Particles::parse(edited);
            const bool restart = settings.localSpace != p.localSpace || settings.seed != p.seed;
            p.applySettings(settings);
            if (restart) {
                p.restart();
            }
            error.clear();
        } catch (const std::exception& e) {
            error = inspectorError(e);
        }
    }
    if (!error.empty()) {
        ImGui::TextWrapped("%s", error.c_str());
    }
}

template <class T, class = void> struct InspectorHasEnabled : std::false_type {};
template <class T>
struct InspectorHasEnabled<T, std::void_t<decltype(std::declval<T&>().enabled)>> : std::true_type {
};
template <class T>
inline bool
componentHeader(World& world, Entity entity, const char* name, const T& defaults = T{}) {
    static T resetDefaults{};
    resetDefaults = defaults;
    EditorValues::setDefaultObject(&world.get<T>(entity), &resetDefaults, sizeof(T));

    ImGui::Spacing();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4);
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(.16f, .23f, .31f, 1));
    const char* display = !std::strcmp(name, "BoneAttachment")  ? "Bone Attachment"
                          : !std::strcmp(name, "CloudSystem")   ? "Clouds"
                          : !std::strcmp(name, "CameraEffects") ? "Camera Effects"
                          : !std::strcmp(name, "NavMeshAgent")  ? "Navmesh Agent"
                          : !std::strcmp(name, "TPSCamera")     ? "TPS Camera"
                          : !std::strcmp(name, "FPSCamera")     ? "FPS Camera"
                                                                : name;
    constexpr bool hasSwitch = InspectorHasEnabled<T>::value || std::is_same_v<T, Camera>;
    const bool open = ImGui::CollapsingHeader(display, ImGuiTreeNodeFlags_DefaultOpen);
    const auto header = ImGui::GetItemRectMin(), end = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(header.x, header.y + 3),
                                              ImVec2(header.x + 3, end.y - 3),
                                              ImGui::GetColorU32(ImGuiCol_CheckMark),
                                              2);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    bool remove = false;
    if (ImGui::BeginPopupContextItem(name)) {
        if constexpr (hasSwitch) {
            auto& component = world.get<T>(entity);
            if constexpr (std::is_same_v<T, Camera>) {
                if (ImGui::MenuItem(component.active ? "Disable" : "Enable")) {
                    if (component.active) {
                        component.active = false;
                    } else {
                        activateCamera(world, entity);
                    }
                }
            } else if (ImGui::MenuItem(component.enabled ? "Disable" : "Enable")) {
                component.enabled = !component.enabled;
            }
        }

        if (ImGui::MenuItem("Copy values")) {
            componentClipboard.copy<T>(world, entity);
        }
        if (ImGui::MenuItem("Paste values", nullptr, false, componentClipboard.matches<T>())) {
            componentClipboard.paste<T>(world, entity);
        }
        if (ImGui::MenuItem("Reset")) {
            if constexpr (std::is_same_v<T, Transform>) {
                setLocalTransform(world, entity, Transform{});
            } else {
                if constexpr (std::is_base_of_v<LightSettings, T>) {
                    detachLightBake(world, world.get<T>(entity));
                }
                world.get<T>(entity) = defaults;
            }
        }
        ImGui::Separator();
        bool allowed = true;
        if constexpr (std::is_same_v<T, Transform>) {
            allowed = !world.has<Camera>(entity) && !world.has<AudioListener>(entity) &&
                      !world.has<DirectionalLight>(entity) && !world.has<PointLight>(entity) &&
                      !world.has<SpotLight>(entity) && !world.has<Laser>(entity) &&
                      !world.has<Water>(entity) && !world.has<BoneAttachment>(entity) &&
                      !world.has<Vehicle>(entity) && !world.has<CloudSystem>(entity) &&
                      !world.has<River>(entity) && !world.has<Fog>(entity) &&
                      !world.has<CameraEffects>(entity) && !world.has<Terrain>(entity) &&
                      !world.has<Decal>(entity) && !world.has<LightShafts>(entity) &&
                      !world.has<CharacterController>(entity) && !world.has<FPSCamera>(entity) &&
                      !world.has<TPSCamera>(entity) && !world.has<NavMeshAgent>(entity) &&
                      !world.has<NavMeshObstacle>(entity);
        }
        if constexpr (std::is_same_v<T, Collider>) {
            allowed = !world.has<CharacterController>(entity) && !world.has<Vehicle>(entity);
        }
        if constexpr (std::is_same_v<T, RigidBody>) {
            allowed = !world.has<Vehicle>(entity);
        }
        if constexpr (std::is_same_v<T, Camera>) {
            allowed = !world.has<FPSCamera>(entity) && !world.has<TPSCamera>(entity);
        }
        remove = ImGui::MenuItem("Remove component", nullptr, false, allowed);
        if (!allowed) {
            ImGui::TextDisabled(
                "Remove dependent Vehicle / Camera / listener / lights / controller / FPSCamera first");
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginDragDropSource()) {
        int type = -1;
        if constexpr (std::is_same_v<T, Transform>) {
            type = 0;
        }
        if constexpr (std::is_same_v<T, RigidBody>) {
            type = 1;
        }
        if constexpr (std::is_same_v<T, Collider>) {
            type = 2;
        }
        if constexpr (std::is_same_v<T, MeshRenderer>) {
            type = 3;
        }

        if constexpr (std::is_same_v<T, Camera>) {
            type = 6;
        }
        if constexpr (std::is_same_v<T, AudioSource>) {
            type = 7;
        }
        if constexpr (std::is_same_v<T, AudioListener>) {
            type = 8;
        }
        if constexpr (std::is_same_v<T, DirectionalLight>) {
            type = 9;
        }
        if constexpr (std::is_same_v<T, PointLight>) {
            type = 10;
        }
        if constexpr (std::is_same_v<T, SpotLight>) {
            type = 11;
        }
        if constexpr (std::is_same_v<T, Skybox>) {
            type = 12;
        }
        if constexpr (std::is_same_v<T, CharacterController>) {
            type = 13;
        }
        if constexpr (std::is_same_v<T, FPSCamera>) {
            type = 14;
        }
        if constexpr (std::is_same_v<T, Raycast>) {
            type = 15;
        }
        if constexpr (std::is_same_v<T, Animation>) {
            type = 16;
        }
        if constexpr (std::is_same_v<T, ParticleSystem>) {
            type = 17;
        }
        if constexpr (std::is_same_v<T, Laser>) {
            type = 18;
        }
        if constexpr (std::is_same_v<T, CloudSystem>) {
            type = 23;
        }
        if constexpr (std::is_same_v<T, Water>) {
            type = 26;
        }
        if constexpr (std::is_same_v<T, Wind>) {
            type = 36;
        }
        if constexpr (std::is_same_v<T, Canvas>) {
            type = 37;
        }
        if constexpr (std::is_same_v<T, Timer>) {
            type = 35;
        }
        if constexpr (std::is_same_v<T, Recoil>) {
            type = 34;
        }
        if constexpr (std::is_same_v<T, Decal>) {
            type = 33;
        }

        if constexpr (std::is_same_v<T, NavMeshObstacle>) {
            type = 30;
        }

        if constexpr (std::is_same_v<T, Animator>) {
            type = 31;
        }
        if constexpr (std::is_same_v<T, NavMeshAgent>) {
            type = 29;
        }
        if constexpr (std::is_same_v<T, TPSCamera>) {
            type = 28;
        }
        if constexpr (std::is_same_v<T, BoneAttachment>) {
            type = 27;
        }
        if constexpr (std::is_same_v<T, Vehicle>) {
            type = 25;
        }
        if constexpr (std::is_same_v<T, River>) {
            type = 24;
        }
        if constexpr (std::is_same_v<T, Fog>) {
            type = 22;
        }
        if constexpr (std::is_same_v<T, CameraEffects>) {
            type = 21;
        }
        if constexpr (std::is_same_v<T, Terrain>) {
            type = 20;
        }
        if constexpr (std::is_same_v<T, LightShafts>) {
            type = 19;
        }
        EditorComponentPayload payload{entity, type};
        ImGui::SetDragDropPayload("EDITOR_COMPONENT", &payload, sizeof(payload));
        ImGui::TextUnformatted(name);
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const auto* payload = ImGui::AcceptDragDropPayload("EDITOR_COMPONENT")) {
            const auto source = *static_cast<const EditorComponentPayload*>(payload->Data);
            int target = -1;
            const char* names[]{"Transform",
                                "RigidBody",
                                "Collider",
                                "MeshRenderer",
                                "ObjectName",
                                "Retired component",
                                "Camera",
                                "AudioSource",
                                "AudioListener",
                                "DirectionalLight",
                                "PointLight",
                                "SpotLight",
                                "Skybox",
                                "CharacterController",
                                "FPSCamera",
                                "Raycast",
                                "Animation",
                                "ParticleSystem",
                                "Laser",
                                "LightShafts",
                                "Terrain",
                                "CameraEffects",
                                "Fog",
                                "CloudSystem",
                                "River",
                                "Vehicle",
                                "Water",
                                "BoneAttachment",
                                "TPSCamera",
                                "NavMeshAgent",
                                "NavMeshObstacle",
                                "Animator",
                                "", // Reserved removed component slot

                                "Decal",
                                "Recoil",
                                "Timer",
                                "Wind",
                                "Canvas"};
            for (int i = 0; i < 38; ++i) {
                if (!std::strcmp(name, names[i])) {
                    target = i;
                }
            }
            if (source.entity == entity && target >= 0 && source.type != target) {
                auto& order = world.has<InspectorOrder>(entity) ? world.get<InspectorOrder>(entity)
                                                                : world.add(entity,
                                                                            InspectorOrder{{0,
                                                                                            3,
                                                                                            2,
                                                                                            1,
                                                                                            6,
                                                                                            9,
                                                                                            10,
                                                                                            11,
                                                                                            12,
                                                                                            8,
                                                                                            7,
                                                                                            5,
                                                                                            13,
                                                                                            14,
                                                                                            15,
                                                                                            16,
                                                                                            17,
                                                                                            18,
                                                                                            19}});
                auto from = std::find(order.types.begin(), order.types.end(), source.type);
                if (from != order.types.end()) {
                    order.types.erase(from);
                }
                auto to = std::find(order.types.begin(), order.types.end(), target);
                order.types.insert(to, source.type);
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (remove) {
        if constexpr (std::is_same_v<T, Animator>) {
            if (auto* animation = world.tryGet<Animation>(entity)) {
                animation->request(AnimationAction::Stop);
            }
        }
        if constexpr (std::is_base_of_v<LightSettings, T>) {
            detachLightBake(world, world.get<T>(entity));
        }

        world.remove<T>(entity);
        return false;
    }
    return open;
}

inline void drawMaterialAssetInspector(const AssetManager& assets, const std::string& path) {
    ImGui::TextWrapped("Material: %s", path.c_str());
    ImGui::Separator();
    try {
        static MaterialAssetCache cache;
        static std::filesystem::path cacheRoot;
        if (cacheRoot != assets.root) {
            cache.clear();
            cacheRoot = assets.root;
        }
        auto edited = cache.get(assets, path);
        bool changed = false;
        changed |= EditorValues::Combo(
            "Shader",
            &edited.shader,
            "Diffuse\0Diffuse Bumped\0Diffuse Transparent\0Diffuse Reflection\0Stochastic Texture Sampling\0Trees\0");
        changed |= EditorValues::ColorEdit3("Color", &edited.color.x);
        if (edited.shader == 2 || edited.shader == 5) {
            changed |= EditorValues::SliderFloat("Alpha", &edited.alpha, 0, 1);
        }
        auto texture = [&](const char* label, std::string& value) {
            bool result = assetPicker(label, value, &assets, [](const std::string& file) {
                return materialTexturePath(file);
            });
            if (ImGui::BeginDragDropTarget()) {
                if (const auto* drop = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    std::string file = static_cast<const char*>(drop->Data);
                    if (materialTexturePath(file)) {
                        value = file;
                        result = true;
                    }
                }
                ImGui::EndDragDropTarget();
            }
            return result;
        };
        changed |= texture("Texture", edited.texture);
        if (edited.shader == 1 || edited.shader == 4 || edited.shader == 5) {
            changed |= texture("Normal map", edited.normalMap);
            changed |= EditorValues::SliderFloat("Normal strength", &edited.normalStrength, 0, 4);
        }
        float tiling[]{edited.tilingX, edited.tilingY};
        if (EditorValues::DragFloat2("UV tiling", tiling, .05f, -1000, 1000)) {
            edited.tilingX = tiling[0];
            edited.tilingY = tiling[1];
            changed = true;
        }
        changed |= EditorValues::SliderFloat("Specular", &edited.specular, 0, 1);
        ImGui::TextWrapped(
            "Shared asset: edits are saved immediately and affect all objects using this material.");
        if (changed && validMaterial(edited)) {
            saveMaterial(assets, path, edited);
            cache.clear(); // reflect the saved edit on the very next frame
        }
    } catch (const std::exception& error) {
        ImGui::TextWrapped("%s", inspectorError(error).c_str());
    }
}

inline void
drawModelImportInspector(World& world, const AssetManager& assets, const std::string& path) {
    try {
        static std::string current, settings, error, warnings;
        static int partCount = 0;
        static float scale = 1;
        static unsigned revision = ~0u;
        static std::filesystem::file_time_type modified{};
        static auto checked = std::chrono::steady_clock::time_point{};
        const auto key = assets.root.generic_string() + "/" + path;
        auto now = std::chrono::steady_clock::now();
        bool refresh = current != key || revision != modelAssetRevision;
        if (refresh || now - checked > std::chrono::milliseconds(500)) {
            checked = now;
            std::error_code ec;
            const auto stamp =
                std::filesystem::last_write_time(assetContainerPath(assets.resolve(path)), ec);
            if (ec) {
                ImGui::TextDisabled("Model asset is missing or inaccessible.");
                return;
            }
            refresh |= stamp != modified;
            modified = stamp;
        }
        if (refresh) {
            auto documentOwner = modelMetadata(assets, path);
            settings = documentOwner->value("settings", path);
            if (settings != path) {
                documentOwner = modelMetadata(assets, settings);
            }
            const auto& document = *documentOwner;
            scale = modelImportScale(document);
            partCount = document.contains("parts") ? int(document.at("parts").size()) : 0;
            warnings = document.value("warnings", std::string{});
            current = key;
            revision = modelAssetRevision;
            error.clear();
        }
        ImGui::TextWrapped("Model import settings: %s", settings.c_str());
        if (sourceModelAsset(path)) {
            editorHelp(
                "Scale is saved in a small .import.json sidecar. Original model bytes stay unchanged; no converted mesh is created.");
        }
        EditorValues::InputFloat("Import scale", &scale, .001f, .1f, "%.6f");
        editorHelp(
            "Applied before Transform scale (0.000001 to 1000000). Shared instances and their Box collider bounds are updated.");
        if (ImGui::Button("Apply import scale")) {
            try {
                saveModelImportScale(assets, settings, scale);
                world.each<MeshRenderer, Collider>(
                    [&](Entity, MeshRenderer& renderer, Collider& collider) {
                        if (renderer.model.empty() || collider.shape != ColliderShape::Box) {
                            return;
                        }
                        const auto docOwner = modelMetadata(assets, renderer.model);
                        const auto& doc = *docOwner;
                        if (renderer.model != settings &&
                            doc.value("settings", std::string{}) != settings) {
                            return;
                        }
                        const auto mesh = loadModelAsset(assets, renderer.model);
                        Vec3 low = mesh.vertices.front().position, high = low;
                        for (const auto& v : mesh.vertices) {
                            low = {std::min(low.x, v.position.x),
                                   std::min(low.y, v.position.y),
                                   std::min(low.z, v.position.z)};
                            high = {std::max(high.x, v.position.x),
                                    std::max(high.y, v.position.y),
                                    std::max(high.z, v.position.z)};
                        }
                        collider.center = (low + high) * .5f;
                        auto size = high - low;
                        collider.size = {std::max(.001f, size.x),
                                         std::max(.001f, size.y),
                                         std::max(.001f, size.z)};
                    });
                error.clear();
            } catch (const std::exception& e) {
                error = inspectorError(e);
            }
        }
        if (partCount) {
            ImGui::Text("Mesh parts: %d", partCount);
        }
        if (!warnings.empty()) {
            ImGui::TextWrapped("%s", warnings.c_str());
        }
        editorHelp(
            "Double-click the model in Assets to open its 3D viewer and animation player. Expand the model in Assets to access its materials and clips.");
        if (!error.empty()) {
            ImGui::TextWrapped("%s", error.c_str());
        }
    } catch (const std::exception& error) {
        ImGui::TextWrapped("%s", inspectorError(error).c_str());
    }
}

#include "editor/multi_edit.hpp"

namespace HierarchyProperty {
struct Pending {
    std::vector<Entity> roots;
    int kind = 0, value = 0;
    std::string tag;
    bool requested = false;
    World* owner = nullptr;
};
inline Pending pending;
inline void
request(World& world, std::vector<Entity> roots, int kind, int value = 0, std::string tag = {}) {
    pending = {std::move(roots), kind, value, std::move(tag), true, &world};
}
inline void draw(World& world) {
    if (pending.owner != &world) {
        pending = {};
        return;
    }
    if (pending.requested) {
        ImGui::OpenPopup("Apply hierarchy property?");
        pending.requested = false;
    }
    if (ImGui::BeginPopupModal(
            "Apply hierarchy property?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Apply this change to all descendants too?");
        auto apply = [&](bool descendants) {
            std::set<std::pair<unsigned, unsigned>> targets;
            for (auto e : world.entities()) {
                auto ancestor = e;
                for (size_t depth = 0; ancestor != Entity{} && depth <= world.entities().size();
                     ++depth) {
                    if (std::find(pending.roots.begin(), pending.roots.end(), ancestor) !=
                        pending.roots.end()) {
                        targets.insert({e.index, e.generation});
                        break;
                    }
                    if (!descendants) {
                        break;
                    }
                    ancestor = getParent(world, ancestor);
                }
            }
            for (const auto& id : targets) {
                Entity e{id.first, id.second};
                if (!world.alive(e)) {
                    continue;
                }
                if (pending.kind == 0) {
                    if (auto* t = world.tryGet<Transform>(e)) {
                        t->isStatic = pending.value != 0;
                    }
                } else if (pending.kind == 1) {
                    world.add(e, ObjectTag{pending.tag});
                } else {
                    world.add(e, ObjectLayer{pending.value});
                }
            }
            pending = {};
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::Button("Selected only")) {
            apply(false);
        }
        ImGui::SameLine();
        if (ImGui::Button("Include all children")) {
            apply(true);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            pending = {};
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
} // namespace HierarchyProperty

inline void drawMultiObjectInspector(World& world, Entity primary, bool disabled, bool runtime) {
    ImGui::Text("%zu GameObjects selected", hierarchySelection.size());
    ImGui::TextWrapped(
        "Changes below apply to all selected objects. Transform values are local; only edited axes change.");
    ImGui::BeginDisabled(disabled);
    bool active = !world.has<ObjectActivity>(primary) || world.get<ObjectActivity>(primary).enabled;
    if (EditorValues::Checkbox("Active", &active)) {
        for (auto e : hierarchySelection) {
            if (world.alive(e)) {
                setObjectActive(world, e, active);
            }
        }
    }
    if (auto* transform = world.tryGet<Transform>(primary)) {
        bool isStatic = transform->isStatic;
        if (EditorValues::Checkbox("Static", &isStatic)) {
            HierarchyProperty::request(world, hierarchySelection, 0, isStatic);
        }
        const auto original = localTransform(world, primary);
        auto position = original.position, scale = original.scale;
        auto rotation = rotationToEuler(original.rotation);
        const auto oldRotation = rotation;
        const bool moved = editVector("Position", position);
        const bool turned = editVector("Rotation", rotation, .5f, -360, 360);
        const bool scaled = editVector("Scale", scale, .01f, -10000, 10000, {1, 1, 1});
        if (moved || turned || scaled) {
            auto axes = [](Vec3& dst, Vec3 before, Vec3 after) {
                if (before.x != after.x) {
                    dst.x = after.x;
                }
                if (before.y != after.y) {
                    dst.y = after.y;
                }
                if (before.z != after.z) {
                    dst.z = after.z;
                }
            };
            // Capture every local pose before changing parents. Apply parents first
            // so selecting a parent and child cannot corrupt the child's other axes.
            std::vector<std::pair<Entity, Transform>> poses;
            for (auto e : hierarchySelection) {
                if (world.has<Transform>(e)) {
                    poses.emplace_back(e, localTransform(world, e));
                }
            }
            auto depth = [&](Entity e) {
                unsigned result = 0;
                for (auto parent = getParent(world, e); world.alive(parent) && result < 128;
                     parent = getParent(world, parent)) {
                    ++result;
                }
                return result;
            };
            std::stable_sort(poses.begin(), poses.end(), [&](const auto& a, const auto& b) {
                return depth(a.first) < depth(b.first);
            });
            for (auto& [e, local] : poses) {
                updateHierarchy(world);
                if (moved) {
                    axes(local.position, original.position, position);
                }
                if (scaled) {
                    axes(local.scale, original.scale, scale);
                }
                if (turned) {
                    auto angles = rotationToEuler(local.rotation);
                    axes(angles, oldRotation, rotation);
                    local.rotation = rotationFromEuler(angles);
                }
                setLocalTransform(world, e, local);
            }
        }
    }
    const auto tag = TagSettings::get(world, primary);
    if (ImGui::BeginCombo("Tag", tag.c_str())) {
        for (const auto& name : TagSettings::names) {
            if (ImGui::Selectable(name.c_str(), tag == name)) {
                HierarchyProperty::request(world, hierarchySelection, 1, 0, name);
            }
        }
        ImGui::EndCombo();
    }
    int layer = LayerSettings::effective(world, primary);
    if (ImGui::BeginCombo("Layer", LayerSettings::names[layer].c_str())) {
        for (int i = 0; i < 32; ++i) {
            if (!LayerSettings::names[i].empty() &&
                ImGui::Selectable(LayerSettings::names[i].c_str(), layer == i)) {
                HierarchyProperty::request(world, hierarchySelection, 2, i);
            }
        }
        ImGui::EndCombo();
    }
    MultiEdit::draw(world, primary, runtime);
    ImGui::EndDisabled();
}

inline void drawInspector(World& world,
                          Entity selected,
                          const EditorRect& rect,
                          const MeshHandle* meshes,
                          bool editingGizmo,
                          const AssetManager* assets = nullptr,
                          int meshCount = 4,
                          const std::string& selectedAsset = {},
                          bool runtime = false,
                          Entity* savePrefabRequest = nullptr) {
    if (dockedEditor && !panelOpen[1]) {
        return;
    }
    placeEditorPanel(rect);
    static std::string componentAllocationError;
    if (beginEditorPanel("Inspector", fixedPanelFlags)) {
        HierarchyProperty::draw(world);
        if (!componentAllocationError.empty()) {
            ImGui::TextWrapped("%s", componentAllocationError.c_str());
            if (ImGui::SmallButton("Dismiss allocation error")) {
                componentAllocationError.clear();
            }
        }
        if (assets && modelAsset(selectedAsset)) {
            ImGui::BeginDisabled(editingGizmo || runtime);
            ImGui::TextWrapped("%s", selectedAsset.c_str());
            if (ImGui::Button("Open model viewer and settings")) {
                assetViewerRequest = selectedAsset;
            }
            ImGui::EndDisabled();
        } else if (assets && materialAsset(selectedAsset)) {
            ImGui::BeginDisabled(editingGizmo || runtime);
            drawMaterialAssetInspector(*assets, selectedAsset);
            ImGui::EndDisabled();
        } else if (!world.alive(selected)) {
            ImGui::TextDisabled("Select a GameObject in Hierarchy or Scene.");
        } else if (hierarchySelection.size() > 1 &&
                   std::find(hierarchySelection.begin(), hierarchySelection.end(), selected) !=
                       hierarchySelection.end()) {
            drawMultiObjectInspector(world, selected, editingGizmo, runtime);
        } else {
            ImGui::PushID(static_cast<int>(selected.index));
            ImGui::BeginDisabled(editingGizmo);
            const float available = ImGui::GetContentRegionAvail().x;
            bool objectActive =
                !world.has<ObjectActivity>(selected) || world.get<ObjectActivity>(selected).enabled;
            if (EditorValues::Checkbox("##Active", &objectActive)) {
                setObjectActive(world, selected, objectActive);
            }
            ImGui::SameLine();
            auto* objectName = world.tryGet<ObjectName>(selected);
            char name[257];
            std::snprintf(name, sizeof(name), "%s", objectName ? objectName->value.c_str() : "");
            ImGui::SetNextItemWidth(std::max(30.f, available - ImGui::GetFrameHeight() - 100.f));
            if (EditorValues::InputText("##Name", name, sizeof(name))) {
                world.add(selected, ObjectName{name});
            }
            ImGui::SameLine();
            if (auto* t = world.tryGet<Transform>(selected)) {
                bool value = t->isStatic;
                if (EditorValues::Checkbox("Static", &value)) {
                    HierarchyProperty::request(world, {selected}, 0, value);
                }
            }
            const auto tag = TagSettings::get(world, selected);
            const float tagLayerWidth = std::max(
                1.f, (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * .5f);
            ImGui::SetNextItemWidth(tagLayerWidth);
            if (ImGui::BeginCombo("##Tag", ("Tag   " + tag).c_str())) {
                for (const auto& name : TagSettings::names) {
                    if (ImGui::Selectable(name.c_str(), tag == name)) {
                        HierarchyProperty::request(world, {selected}, 1, 0, name);
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            int layer = LayerSettings::effective(world, selected);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##Layer", ("Layer   " + LayerSettings::names[layer]).c_str())) {
                for (int i = 0; i < 32; ++i) {
                    if (!LayerSettings::names[i].empty() &&
                        ImGui::Selectable(LayerSettings::names[i].c_str(), layer == i)) {
                        HierarchyProperty::request(world, {selected}, 2, i);
                    }
                }
                ImGui::EndCombo();
            }
            Entity prefabRoot = selected;
            for (std::size_t depth = 0; depth < world.entities().size() && world.alive(prefabRoot);
                 ++depth) {
                if (const auto* link = world.tryGet<PrefabInstance>(prefabRoot)) {
                    ImGui::TextWrapped("Prefab: %s", link->asset.c_str());
                    ImGui::BeginDisabled(runtime || !savePrefabRequest);
                    if (ImGui::Button("Save to Prefab") && savePrefabRequest) {
                        *savePrefabRequest = prefabRoot;
                    }
                    ImGui::EndDisabled();
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(
                            "Save this instance and all its children to the linked prefab asset.");
                    }
                    break;
                }
                prefabRoot = getParent(world, prefabRoot);
            }
            ImGui::Separator();
            auto ordered = world.has<InspectorOrder>(selected)
                               ? world.get<InspectorOrder>(selected).types
                               : std::vector<int>{0,  3,  2,  1,  6,  9,  10, 11, 12, 8,  7,  5,
                                                  13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24,
                                                  25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36,
                                                  37};
            for (int id :
                 {0,  3,  2,  1,  6,  9,  10, 11, 12, 8,  7,  5,  13, 14, 15, 16, 17, 18,
                  19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36,
                  37}) {
                if (std::find(ordered.begin(), ordered.end(), id) == ordered.end()) {
                    ordered.push_back(id);
                }
            }
            for (int componentID : ordered) {
                if (componentID == 36) {
                    if (auto* source = world.tryGet<Wind>(selected);
                        source && componentHeader<Wind>(world, selected, "Wind")) {
                        auto edited = *source;
                        EditorValues::Checkbox("Enabled", &edited.enabled);
                        for (const auto& field : Wind::fields) {
                            EditorValues::DragFloat(field.name,
                                                    &(edited.*field.member),
                                                    .01f,
                                                    field.low,
                                                    field.high,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp);
                        }
                        if (edited.valid()) {
                            *source = edited;
                        }
                        editorHelp(
                            "Global foliage wind. First enabled active Wind wins. Horizontal direction, coherent gusts and separate grass/tree bending. Visual only: colliders stay stable. No Wind means no sway.");
                    }
                }

                if (componentID == 37) {
                    if (auto* canvas = world.tryGet<Canvas>(selected);
                        canvas && componentHeader<Canvas>(world, selected, "Canvas")) {
                        EditorValues::Checkbox("Enabled", &canvas->enabled);
                        assetPicker("RML document",
                                    canvas->rml,
                                    assets,
                                    [](const std::string& path) {
                                        return canvasAssetPathValid(path, ".rml");
                                    });
                        assetPicker("RCSS stylesheet",
                                    canvas->rcss,
                                    assets,
                                    [](const std::string& path) {
                                        return canvasAssetPathValid(path, ".rcss");
                                    });
                        editorHelp("Canvas is a screen-space RmlUi document. Assign .rml and optional .rcss assets; files and linked resources resolve from the project's Assets folder. The Game view previews it while editing.");
                    }
                }

                if (componentID == 35) {
                    if (auto* t = world.tryGet<Timer>(selected);
                        t && componentHeader<Timer>(world, selected, "Timer")) {
                        if (EditorValues::DragFloat(
                                "Duration (seconds)", &t->duration, .01f, .001f, 1000000.f)) {
                            t->duration = std::isfinite(t->duration)
                                              ? std::clamp(t->duration, .001f, 1000000.f)
                                              : 1.f;
                        }
                        EditorValues::Checkbox("Loop", &t->loop);
                        EditorValues::Checkbox("Auto start", &t->autoStart);
                        ImGui::TextDisabled(
                            "Elapsed %.3f / Remaining %.3f", t->elapsed, t->remaining());
                        if (runtime) {
                            if (ImGui::Button("Start##Timer")) {
                                t->start();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button(t->paused ? "Resume##Timer" : "Pause##Timer")) {
                                if (t->paused) {
                                    t->resume();
                                } else {
                                    t->pause();
                                }
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Stop##Timer")) {
                                t->stop();
                            }
                        }
                        editorHelp("Owner callback: onTimerTimeout()");
                    }
                }
                if (componentID == 31) {
                    if (auto* a = world.tryGet<Animator>(selected);
                        a && componentHeader<Animator>(world, selected, "Animator")) {
                        assetPicker("Controller", a->controller, assets, [](const std::string& p) {
                            return Animators::controllerAsset(p);
                        });
                        if (ImGui::BeginDragDropTarget()) {
                            if (const auto* p = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                const std::string path = static_cast<const char*>(p->Data);
                                if (Animators::controllerAsset(path)) {
                                    a->controller = path;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        EditorValues::Checkbox("Play on start", &a->playOnStart);
                        if (ImGui::Button(a->controller.empty() ? "Create controller"
                                                                : "Edit controller")) {
                            animatorOpenRequested = true;
                            animatorRequestedPath = a->controller;
                            animatorRequestedOwner = selected;
                        }
                        const auto* state = a->definition
                                                ? Animators::findState(*a->definition, a->state)
                                                : nullptr;
                        ImGui::Text("State: %s", state ? state->name.c_str() : "None");
                        if (!a->error.empty()) {
                            ImGui::TextWrapped("%s", a->error.c_str());
                        }
                        editorHelp(
                            "State-machine controller. Add .leanim states, link transitions and edit fade/conditions in the controller graph. Animator owns this object's Animation playback during Play.");
                    }
                }

                if (componentID == 34) {
                    if (auto* c = world.tryGet<Recoil>(selected);
                        c && componentHeader<Recoil>(world, selected, "Recoil")) {
                        for (const auto& f : Recoils::fields) {
                            EditorValues::DragFloat(f.name,
                                                    &(c->*(f.member)),
                                                    .01f,
                                                    f.low,
                                                    f.high,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp);
                        }
                        EditorValues::Checkbox("Play on start", &c->playOnStart);
                        EditorValues::Checkbox("Sequence loop", &c->sequenceLoop);
                        c->burstCount = std::clamp(c->burstCount, 0, 100000);
                        EditorValues::InputInt("Burst count (0 = repeat)", &c->burstCount);
                        c->burstCount = std::clamp(c->burstCount, 0, 100000);
                        EditorValues::InputInt("Random seed", &c->seed);
                        c->seed = std::max(0, c->seed);
                        for (std::size_t i = 0; i < c->sequence.size(); ++i) {
                            ImGui::PushID(int(i));
                            auto& k = c->sequence[i];
                            EditorValues::DragFloat("Time",
                                                    &k.time,
                                                    .01f,
                                                    0,
                                                    3600,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp);
                            EditorValues::DragFloat("Strength",
                                                    &k.strength,
                                                    .01f,
                                                    0,
                                                    10,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp);
                            if (ImGui::SmallButton("Remove key")) {
                                c->sequence.erase(c->sequence.begin() + i);
                                ImGui::PopID();
                                break;
                            }
                            ImGui::PopID();
                        }
                        if (c->sequence.size() < 256 && ImGui::Button("Add sequence key")) {
                            c->sequence.push_back(
                                {c->sequence.empty() ? 0 : c->sequence.back().time + c->interval,
                                 1});
                        }
                        std::stable_sort(
                            c->sequence.begin(),
                            c->sequence.end(),
                            [](const auto& a, const auto& b) { return a.time < b.time; });
                        if (ImGui::Button("Trigger")) {
                            c->trigger();
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Start burst")) {
                            c->start();
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Play sequence")) {
                            c->startSequence();
                        }
                        if (ImGui::Button("Stop firing")) {
                            c->stop();
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Reset recoil")) {
                            c->reset();
                        }
                    }
                }

                if (componentID == 33) {
                    if (auto* d = world.tryGet<Decal>(selected);
                        d && componentHeader<Decal>(world, selected, "Decal")) {
                        auto edited = *d;
                        EditorValues::bindDefaults(edited);

                        assetPicker("Texture", edited.texture, assets, [](const std::string& path) {
                            return materialTexturePath(path);
                        });
                        EditorValues::ColorEdit3("Tint", &edited.color.x);
                        EditorValues::SliderFloat("Opacity", &edited.opacity, 0, 1);
                        EditorValues::DragFloat("Width", &edited.width, .01f, .001f, 1000);
                        EditorValues::DragFloat("Height", &edited.height, .01f, .001f, 1000);
                        EditorValues::DragFloat(
                            "Projection depth", &edited.depth, .01f, .001f, 1000);
                        ImGui::InputInt("Sorting order", &edited.sortingOrder);
                        if (ImGui::TreeNode("Receiver layers")) {
                            for (int i = 0; i < 32; ++i) {
                                if (!LayerSettings::names[i].empty()) {
                                    bool receive = (edited.layerMask & (1u << i)) != 0;
                                    if (ImGui::Checkbox(LayerSettings::names[i].c_str(),
                                                        &receive)) {
                                        if (receive) {
                                            edited.layerMask |= 1u << i;
                                        } else {
                                            edited.layerMask &= ~(1u << i);
                                        }
                                    }
                                }
                            }
                            ImGui::TreePop();
                        }
                        try {
                            *d = Decals::parse(Decals::settings(edited));
                        } catch (...) {
                        }
                    }
                }

                if (auto* p = world.tryGet<ParticleSystem>(selected);
                    componentID == 17 && p &&
                    componentHeader<ParticleSystem>(world, selected, "ParticleSystem")) {
                    drawParticleSettings(*p, assets);
                }

                if (auto* t = world.tryGet<Transform>(selected);
                    componentID == 0 && t &&
                    componentHeader<Transform>(world, selected, "Transform")) {
                    const bool child = getParent(world, selected) != Entity{};
                    auto edited = localTransform(world, selected);
                    bool transformChanged =
                        editVector(child ? "Local position" : "Position", edited.position);
                    static RotationEditorState rotationState;
                    rotationState.sync(selected, edited.rotation);
                    Vec3 rotation = rotationState.angles;
                    if (editVector("Rotation", rotation, .5f, -360, 360)) {
                        edited.rotation = rotationState.apply(rotation);
                        transformChanged = true;
                    }
                    const auto* c = world.tryGet<Collider>(selected);
                    if (c && c->shape != ColliderShape::Box && c->shape != ColliderShape::Sphere) {
                        float size = edited.scale.x;
                        const float defaultScale = 1;
                        EditorValues::setDefaultObject(&size, &defaultScale, sizeof(size));
                        if (EditorValues::DragFloat("Uniform scale",
                                                    &size,
                                                    0.02f,
                                                    0.05f,
                                                    100,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp) &&
                            std::isfinite(size)) {
                            edited.scale = {size, size, size};
                            transformChanged = true;
                        }
                    } else {
                        transformChanged |=
                            editVector("Scale", edited.scale, 0.02f, 0.05f, 100, {1, 1, 1});
                    }
                    if (transformChanged) {
                        setLocalTransform(world, selected, edited);
                    }
                }
                if (auto* r = world.tryGet<MeshRenderer>(selected);
                    componentID == 3 && r &&
                    componentHeader<MeshRenderer>(
                        world, selected, "MeshRenderer", MeshRenderer{meshes[0]})) {
                    if (assetPicker("Model asset",
                                    r->model,
                                    assets,
                                    [](const std::string& path) { return modelAsset(path); }) &&
                        r->model.empty()) {
                        r->mesh = meshes[0];
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const auto* drop = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                            std::string path = static_cast<const char*>(drop->Data);
                            if (modelAsset(path)) {
                                r->model = path;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (assets && !r->model.empty()) {
                        static std::string lodStatus;
                        ImGui::BeginDisabled(runtime);
                        editorHelp("LOD generation is opt-in (shared model asset).");
                        if (ImGui::Button("Generate LODs (50% / 20%)")) {
                            try {
                                const bool generated = generateMeshLODs(*assets, r->model);
                                lodStatus =
                                    generated
                                        ? "LODs generated (available reductions only). Switch distances: 20m / 50m."
                                        : "Already at the minimum safe topology for these error limits; existing LODs kept.";
                            } catch (const std::exception& e) {
                                lodStatus = inspectorError(e);
                            }
                        }
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip(
                                "Preserves attribute seams; standalone borders may simplify. Single unskinned meshes only. Switches at 20m / 50m; original retained for shadows, physics and lightmaps.");
                        }
                        ImGui::EndDisabled();
                        if (!lodStatus.empty()) {
                            ImGui::TextWrapped("%s", lodStatus.c_str());
                        }
                    }
                    const char* names[]{"Cube", "Sphere", "Capsule", "Cone", "Plane"};
                    int current = -1;
                    for (int i = 0; i < std::min(meshCount, 5); ++i) {
                        if (r->mesh.id == meshes[i].id) {
                            current = i;
                        }
                    }
                    if (ImGui::BeginCombo("Mesh", current < 0 ? "Custom" : names[current])) {
                        for (int i = 0; i < std::min(meshCount, 5); ++i) {
                            if (ImGui::Selectable(names[i], current == i)) {
                                r->mesh = meshes[i];
                                r->model.clear();
                                if (i != 0 && i != 1) {
                                    if (auto* t = world.tryGet<Transform>(selected)) {
                                        const float scale =
                                            std::clamp(std::max({std::abs(t->scale.x),
                                                                 std::abs(t->scale.y),
                                                                 std::abs(t->scale.z)}),
                                                       0.05f,
                                                       100.0f);
                                        t->scale = {scale, scale, scale};
                                    }
                                }
                                if (auto* c = world.tryGet<Collider>(selected)) {
                                    c->shape =
                                        i == 4 ? ColliderShape::Box : static_cast<ColliderShape>(i);
                                    c->size = i == 4 ? Vec3{16, .1f, 16} : Vec3{1, 1, 1};
                                    c->center = i == 4 ? Vec3{0, -.05f, 0} : Vec3{};
                                    c->radius = 0.5f;
                                    c->height = 1;
                                }
                            }
                        }
                        ImGui::EndCombo();
                    }
                    EditorValues::Checkbox("Cast shadow", &r->castShadow);
                    if (assets) {
                        static std::string materialError;
                        try {
                            if (assetPicker(
                                    "Material", r->material, assets, [](const std::string& file) {
                                        return materialAsset(file);
                                    })) {
                                r->materialOverrides = 0;
                            }
                            if (ImGui::BeginDragDropTarget()) {
                                if (const auto* payload =
                                        ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                    std::string path = static_cast<const char*>(payload->Data);
                                    if (materialAsset(path)) {
                                        r->material = path;
                                        r->materialOverrides = 0;
                                    }
                                }
                                ImGui::EndDragDropTarget();
                            }
                            static char materialName[128] = "NewMaterial";
                            static bool focusMaterialName = false;
                            bool createRequested = false;
                            if (ImGui::BeginPopupContextItem("Material slot actions")) {
                                createRequested =
                                    ImGui::MenuItem("Create Material", nullptr, false, !runtime);
                                ImGui::EndPopup();
                            }
                            if (!runtime && r->material.empty() &&
                                ImGui::SmallButton("Create Material")) {
                                createRequested = true;
                            }
                            if (createRequested) {
                                std::snprintf(materialName, sizeof(materialName), "NewMaterial");
                                materialError.clear();
                                focusMaterialName = true;
                                ImGui::OpenPopup("Create Material asset");
                            }
                            if (!runtime &&
                                ImGui::BeginPopupModal("Create Material asset",
                                                       nullptr,
                                                       ImGuiWindowFlags_AlwaysAutoResize)) {
                                ImGui::TextUnformatted("Name the material (saved in Assets)");
                                if (focusMaterialName) {
                                    ImGui::SetKeyboardFocusHere();
                                    focusMaterialName = false;
                                }
                                const bool enter =
                                    EditorValues::InputText("Name",
                                                            materialName,
                                                            sizeof(materialName),
                                                            ImGuiInputTextFlags_EnterReturnsTrue |
                                                                ImGuiInputTextFlags_AutoSelectAll);
                                if (ImGui::Button("Create") || enter) {
                                    try {
                                        std::string name = materialName;
                                        const auto first = name.find_first_not_of(" \t");
                                        name = first == std::string::npos
                                                   ? ""
                                                   : name.substr(first,
                                                                 name.find_last_not_of(" \t") -
                                                                     first + 1);
                                        if (AssetManager::extension(name) == ".mat") {
                                            name.resize(name.size() - 4);
                                        }
                                        if (name.empty() || name == "." || name == ".." ||
                                            name.back() == '.' || name.back() == ' ' ||
                                            name.find_first_of("/\\:*?\"<>|") !=
                                                std::string::npos) {
                                            throw std::runtime_error(
                                                "Enter a filename without folders or special characters");
                                        }
                                        for (unsigned char c : name) {
                                            if (c < 32) {
                                                throw std::runtime_error(
                                                    "Invalid filename character");
                                            }
                                        }
                                        std::string device =
                                            std::filesystem::path(name).stem().string();
                                        for (auto& c : device) {
                                            c = static_cast<char>(
                                                std::toupper(static_cast<unsigned char>(c)));
                                        }
                                        if (device == "CON" || device == "PRN" || device == "AUX" ||
                                            device == "NUL" ||
                                            (device.size() == 4 &&
                                             (device.substr(0, 3) == "COM" ||
                                              device.substr(0, 3) == "LPT") &&
                                             device[3] >= '1' && device[3] <= '9')) {
                                            throw std::runtime_error(
                                                "That filename is reserved on Windows");
                                        }
                                        const auto path = name + ".mat";
                                        if (std::filesystem::exists(assets->resolve(path))) {
                                            throw std::runtime_error(
                                                "A material with that name already exists");
                                        }
                                        MaterialProperties material;
                                        material.color = r->color;
                                        material.specular = r->specular;
                                        saveMaterial(*assets, path, material);
                                        r->material = path;
                                        r->materialOverrides = 0;
                                        materialError.clear();
                                        ImGui::CloseCurrentPopup();
                                    } catch (const std::exception& error) {
                                        materialError = inspectorError(error);
                                    }
                                }
                                ImGui::SameLine();
                                if (ImGui::Button("Cancel") ||
                                    ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                                    materialError.clear();
                                    ImGui::CloseCurrentPopup();
                                }
                                if (!materialError.empty()) {
                                    ImGui::TextWrapped("%s", materialError.c_str());
                                }
                                ImGui::EndPopup();
                            }
                            if (!r->material.empty()) {
                                static MaterialAssetCache componentMaterials;
                                static std::filesystem::path componentMaterialRoot;
                                if (componentMaterialRoot != assets->root) {
                                    componentMaterials.clear();
                                    componentMaterialRoot = assets->root;
                                }
                                auto edited = componentMaterials.get(*assets, r->material);
                                if (runtime) {
                                    edited = applyMaterialOverrides(
                                        edited, r->materialValues, r->materialOverrides);
                                }
                                if (ImGui::TreeNodeEx("Material properties",
                                                      ImGuiTreeNodeFlags_DefaultOpen)) {
                                    bool changed = false;
                                    changed |= EditorValues::Combo(
                                        "Shader",
                                        &edited.shader,
                                        "Diffuse\0Diffuse Bumped\0Diffuse Transparent\0Diffuse Reflection\0Stochastic Texture Sampling\0Trees\0");
                                    changed |=
                                        EditorValues::ColorEdit3("Material color", &edited.color.x);
                                    if (edited.shader == 2 || edited.shader == 5) {
                                        changed |=
                                            EditorValues::SliderFloat("Alpha", &edited.alpha, 0, 1);
                                    }
                                    auto textureField = [&](const char* label, std::string& path) {
                                        ImGui::PushID(label);
                                        bool editedTexture = false;
                                        editedTexture |= assetPicker(
                                            label, path, assets, [](const std::string& file) {
                                                return materialTexturePath(file);
                                            });
                                        if (ImGui::BeginDragDropTarget()) {
                                            if (const auto* payload =
                                                    ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                                std::string value =
                                                    static_cast<const char*>(payload->Data);
                                                if (!value.empty() && materialTexturePath(value)) {
                                                    path = value;
                                                    editedTexture = true;
                                                }
                                            }
                                            ImGui::EndDragDropTarget();
                                        }
                                        ImGui::PopID();
                                        return editedTexture;
                                    };
                                    changed |= textureField("Texture", edited.texture);
                                    if (edited.shader == 1 || edited.shader == 4 ||
                                        edited.shader == 5) {
                                        changed |= textureField("Normal map", edited.normalMap);
                                        changed |= EditorValues::SliderFloat(
                                            "Normal strength", &edited.normalStrength, 0, 4);
                                    }
                                    float tiling[]{edited.tilingX, edited.tilingY};
                                    if (EditorValues::DragFloat2(
                                            "UV tiling", tiling, .05f, -1000, 1000)) {
                                        edited.tilingX = tiling[0];
                                        edited.tilingY = tiling[1];
                                        changed = true;
                                    }
                                    changed |= EditorValues::SliderFloat(
                                        "Material specular", &edited.specular, 0, 1);
                                    ImGui::TextDisabled(
                                        runtime
                                            ? "Temporary instance overrides (discarded on Stop)."
                                            : "Shared asset: edits affect all meshes using this material.");
                                    if (changed && validMaterial(edited)) {
                                        try {
                                            if (runtime) {
                                                r->materialValues = edited;
                                                r->materialOverrides = 255;
                                            } else {
                                                saveMaterial(*assets, r->material, edited);
                                                componentMaterials.clear();
                                            }
                                            materialError.clear();
                                        } catch (const std::exception& e) {
                                            materialError = inspectorError(e);
                                        }
                                    }
                                    if (r->materialOverrides) {
                                        ImGui::TextDisabled("This mesh has instance overrides.");
                                        if (ImGui::SmallButton("Reset material overrides")) {
                                            r->materialOverrides = 0;
                                        }
                                    }
                                    ImGui::TreePop();
                                }
                            }
                        } catch (const std::exception& e) {
                            materialError = inspectorError(e);
                        }
                        if (!materialError.empty()) {
                            ImGui::TextWrapped("%s", materialError.c_str());
                        }
                    }
                    if (r->material.empty()) {
                        float color[]{r->color.x, r->color.y, r->color.z};
                        if (EditorValues::ColorEdit3("Color", color)) {
                            r->color = {color[0], color[1], color[2]};
                        }
                        EditorValues::Checkbox("Checkerboard", &r->checkerboard);
                        EditorValues::SliderFloat("Specular", &r->specular, 0, 1);
                    }
                }
                if (auto* c = world.tryGet<Collider>(selected);
                    componentID == 2 && c &&
                    componentHeader<Collider>(world, selected, "Collider")) {
                    const char* names[]{"Box", "Sphere", "Capsule", "Cone", "Mesh"};
                    int shape = static_cast<int>(c->shape);
                    if (EditorValues::Combo("Collider shape", &shape, names, 5)) {
                        c->shape = static_cast<ColliderShape>(shape);
                        if (c->shape == ColliderShape::Mesh) {
                            c->center = {};
                            c->meshDetail = 15;
                        }
                    }
                    editVector("Center", c->center);
                    if (c->shape == ColliderShape::Mesh) {
                        assetPicker("Mesh source (None = rendered model)",
                                    c->model,
                                    assets,
                                    [](const std::string& path) { return modelAsset(path); });
                        if (ImGui::BeginDragDropTarget()) {
                            if (const auto* drop = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                std::string path = static_cast<const char*>(drop->Data);
                                if (modelAsset(path)) {
                                    c->model = path;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        EditorValues::SliderInt("Mesh detail", &c->meshDetail, 2, 15);
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                            ImGui::SetTooltip(
                                "Lower = fewer triangles. 15 preserves source triangles. Simplification can remove small features.");
                        }
                        editorHelp(
                            "Static triangle-mesh collider. None uses this object's rendered .mesh model. An explicit source overrides it. No cube fallback. RigidBody movement is disabled for this shape.");
                        const auto* visual = world.tryGet<MeshRenderer>(selected);
                        if (c->model.empty() && (!visual || visual->model.empty())) {
                            editorHelp(
                                "No model source: choose a .mesh asset above, or add this collider to a model's mesh child. Primitive meshes require an explicit model source.");
                        }
                    } else if (c->shape == ColliderShape::Box) {
                        editVector("Size", c->size, 0.02f, 0.01f, 10000);
                    } else {
                        EditorValues::DragFloat("Radius",
                                                &c->radius,
                                                0.02f,
                                                0.01f,
                                                10000,
                                                "%.3f",
                                                ImGuiSliderFlags_AlwaysClamp);
                        if (c->shape != ColliderShape::Sphere) {
                            EditorValues::DragFloat("Height",
                                                    &c->height,
                                                    0.02f,
                                                    0.01f,
                                                    10000,
                                                    "%.3f",
                                                    ImGuiSliderFlags_AlwaysClamp);
                        }
                    }
                    EditorValues::Checkbox("Is trigger", &c->isTrigger);
                    ImGui::SeparatorText("Contact surface");
                    ImGui::TextDisabled(
                        "Surface properties also apply to static colliders (no RigidBody).");
                    EditorValues::SliderFloat("Friction", &c->friction, 0, 1);
                    EditorValues::SliderFloat("Bounciness", &c->bounciness, 0, 1);
                }
                if (auto* rb = world.tryGet<RigidBody>(selected);
                    componentID == 1 && rb &&
                    componentHeader<RigidBody>(world, selected, "RigidBody")) {
                    const bool ignoredByController = world.has<CharacterController>(selected);
                    if (ignoredByController) {
                        ImGui::TextWrapped(
                            "Ignored while CharacterController is attached; remove this legacy component.");
                    }
                    ImGui::BeginDisabled(ignoredByController);
                    EditorValues::DragFloat(
                        "Mass", &rb->mass, 0.1f, 0, 1000000, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::Checkbox("Use gravity", &rb->useGravity);
                    EditorValues::Checkbox("Float on rivers", &rb->floatOnRivers);
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(
                            "Opt-in buoyancy and water damping. Requires a dynamic body, gravity and a non-trigger primitive collider. Only active during simulation.");
                    }
                    EditorValues::Checkbox("Kinematic", &rb->isKinematic);
                    EditorValues::DragFloat(
                        "Drag", &rb->drag, .01f, 0, 100, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::DragFloat("Angular drag",
                                            &rb->angularDrag,
                                            .01f,
                                            0,
                                            100,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    editVector("Linear velocity", rb->linearVelocity);
                    editVector("Angular velocity", rb->angularVelocity);
                    ImGui::EndDisabled();
                }
                if (auto* camera = world.tryGet<Camera>(selected);
                    componentID == 6 && camera &&
                    componentHeader<Camera>(world, selected, "Camera")) {
                    Camera edited = *camera;
                    EditorValues::bindDefaults(edited);
                    if (camera->active) {
                        ImGui::TextDisabled("Active game camera");
                    } else if (ImGui::Button("Set Active Camera")) {
                        activateCamera(world, selected);
                    }
                    edited.active = camera->active;
                    EditorValues::Checkbox("Orthographic", &edited.orthographic);
                    EditorValues::DragFloat(
                        "Field of view (degrees)", &edited.fieldOfView, .1f, 1, 178);
                    EditorValues::DragFloat(
                        "Orthographic size", &edited.orthographicSize, .1f, .01f, 1000000);
                    EditorValues::DragFloat(
                        "Near clip", &edited.nearClip, .001f, .020f, edited.farClip - .001f);
                    EditorValues::DragFloat(
                        "Far clip", &edited.farClip, 1, edited.nearClip + .001f, 1000000);
                    float viewport[]{edited.viewportX,
                                     edited.viewportY,
                                     edited.viewportWidth,
                                     edited.viewportHeight};
                    const float defaultViewport[]{0, 0, 1, 1};
                    EditorValues::setDefaultObject(viewport, defaultViewport, sizeof(viewport));
                    if (EditorValues::DragFloat4("Viewport", viewport, .005f, 0, 1)) {
                        edited.viewportX = viewport[0];
                        edited.viewportY = viewport[1];
                        edited.viewportWidth = viewport[2];
                        edited.viewportHeight = viewport[3];
                    }
                    if (validCamera(edited)) {
                        *camera = edited;
                    }
                    if (ImGui::Button("Clear camera target")) {
                        camera->tracking = false;
                        camera->following = false;
                        camera->targetEntity = {};
                    }
                }
                if (componentID == 23) {
                    if (auto* component = world.tryGet<CloudSystem>(selected);
                        component && componentHeader<CloudSystem>(world, selected, "CloudSystem")) {
                        auto edited = *component;
                        EditorValues::bindDefaults(edited);
                        auto* c = &edited;

                        EditorValues::Checkbox("Volumetric", &c->volumetric);
                        EditorValues::ColorEdit3("Color", &c->color.x);
                        editVector("Size", c->size, .1f, .1f, 10000);
                        EditorValues::SliderFloat("Coverage", &c->coverage, 0, 1);
                        EditorValues::SliderFloat("Density", &c->density, 0, 10);
                        EditorValues::DragFloat("Noise scale", &c->scale, .001f, .001f, 10);
                        EditorValues::DragFloat("Wind speed", &c->speed, .1f, -100, 100);
                        EditorValues::SliderFloat("Opacity", &c->opacity, 0, 1);
                        EditorValues::SliderInt("Volume steps", &c->steps, 4, 24);
                        editorHelp(
                            "2D: one procedural layer. Volumetric: bounded box raymarch. Move the Transform to cloud altitude; keep volumes away from intersecting opaque geometry.");
                        if (Environment::valid(edited)) {
                            *component = edited;
                        }
                    }
                }
                if (componentID == 25) {
                    if (auto* v = world.tryGet<Vehicle>(selected);
                        v && componentHeader<Vehicle>(world, selected, "Vehicle")) {
                        auto edited = *v;
                        EditorValues::bindDefaults(edited);

                        editorHelp(
                            "Four-wheel spring/damper suspension supports the chassis. Center-of-mass offsets tune balance without locking pitch or roll; slopes, jumps and flips remain free.");
#define VEHICLE_UI(name, value, lo, hi)                                                            \
    EditorValues::DragFloat(                                                                       \
        #name, &edited.name, .05f, lo, hi, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        VEHICLE_SETTINGS(VEHICLE_UI)
#undef VEHICLE_UI
                        if (Vehicles::valid(edited)) {
                            *v = edited;
                        }
                        ImGui::Text("Speed: %.1f km/h | Grounded wheels: %d/4",
                                    v->speed * 3.6f,
                                    v->groundedWheels);
                        editorHelp(
                            "Local -Z is forward. Four-wheel raycast suspension, front steering, all-wheel drive, rear handbrake. Requires a dynamic RigidBody and a primitive chassis Collider. Drive through Lua throttle/steering/brake/handbrake properties.");
                    }
                }
                if (componentID == 27) {
                    if (auto* b = world.tryGet<BoneAttachment>(selected);
                        b && componentHeader<BoneAttachment>(world, selected, "BoneAttachment")) {

                        if (referencePicker(
                                "Animated model", world, b->source, "MeshRenderer", [&](Entity e) {
                                    return e != selected && world.has<Transform>(e) &&
                                           !BoneAttachments::sourceModel(world, e).empty();
                                })) {
                            b->node = -1;
                        }
                        if (assets && world.alive(b->source)) {
                            try {
                                const auto& doc = BoneAttachments::skeleton(
                                    *assets, BoneAttachments::sourceModel(world, b->source));
                                const auto& nodes = doc.names;
                                std::string preview = b->node >= 0 && size_t(b->node) < nodes.size()
                                                          ? nodes[b->node]
                                                          : "Select bone/node";
                                if (ImGui::BeginCombo("Bone", preview.c_str())) {
                                    for (size_t i = 0; i < nodes.size(); ++i) {
                                        ImGui::PushID(int(i));
                                        auto text = nodes[i] + " [" + std::to_string(i) + "]";
                                        if (ImGui::Selectable(text.c_str(), b->node == int(i))) {
                                            b->node = int(i);
                                        }
                                        ImGui::PopID();
                                    }
                                    ImGui::EndCombo();
                                }
                            } catch (const std::exception& ex) {
                                ImGui::TextWrapped("%s", inspectorError(ex).c_str());
                            }
                        }
                        editVector("Position offset", b->offset, .01f, -100000, 100000);
                        editVector("Rotation offset", b->rotation, .5f, -36000, 36000);
                        if (!b->error.empty()) {
                            ImGui::TextWrapped("%s", b->error.c_str());
                        }
                    }
                }
                if (componentID == 26) {
                    if (auto* w = world.tryGet<Water>(selected);
                        w && componentHeader<Water>(world, selected, "Water")) {

                        if (assets) {
                            assetPicker("Water mesh (optional)",
                                        w->mesh,
                                        assets,
                                        [](const std::string& path) { return modelAsset(path); });
                        }
                        editorHelp(
                            "Empty mesh uses this object's MeshRenderer. Upward triangles define contacts and buoyancy; holes stay open. Water is not a sealed fluid volume.");
                        drawWaterSettings(*w);
                        EditorValues::Checkbox("Flowing", &w->flowing);
                        EditorValues::DragFloat("Flow speed", &w->speed, .1f, -100, 100);
                        EditorValues::SliderFloat("Flow amount", &w->flowAmount, 0, 2);
                        EditorValues::ColorEdit3("Water color", &w->color.x);
                        EditorValues::SliderFloat("Opacity", &w->opacity, 0, 1);
                        EditorValues::SliderFloat("Surface detail", &w->waveStrength, 0, 1);
                        EditorValues::Checkbox("Collider contact effects", &w->collisionEffects);
                        EditorValues::SliderFloat("Contact strength", &w->collisionStrength, 0, 2);
                    }
                }
                if (componentID == 24) {
                    if (auto* component = world.tryGet<River>(selected);
                        component && componentHeader<River>(world, selected, "River")) {
                        auto edited = *component;
                        EditorValues::bindDefaults(edited);
                        auto* r = &edited;

                        EditorValues::Checkbox("Edit curve in Scene", &r->editCurve);
                        drawWaterSettings(*r);
                        EditorValues::ColorEdit3("Water color", &r->color.x);
                        EditorValues::DragFloat("Width", &r->width, .1f, .05f, 1000);
                        EditorValues::SliderFloat("Opacity", &r->opacity, 0, 1);
                        EditorValues::Checkbox("Flowing", &r->flowing);
                        EditorValues::SliderFloat("Flow amount", &r->flowAmount, 0, 2);
                        EditorValues::DragFloat("Flow speed", &r->speed, .1f, -100, 100);
                        EditorValues::Checkbox("Transparent water shader", &r->transparent);
                        EditorValues::Checkbox("Collider contact effects", &r->collisionEffects);
                        EditorValues::SliderFloat("Contact strength", &r->collisionStrength, 0, 2);
                        EditorValues::DragFloat("Ripple scale", &r->waveScale, .05f, .01f, 100);
                        EditorValues::SliderFloat("Surface detail", &r->waveStrength, 0, 1);
                        EditorValues::SliderFloat("Edge foam", &r->foam, 0, 1);
                        EditorValues::SliderInt("Curve subdivisions", &r->subdivisions, 2, 32);
                        if (ImGui::TreeNode("Curve points")) {
                            ImGui::BeginDisabled(r->points.size() >= 64);
                            if (ImGui::Button("Add at start")) {
                                r->points.insert(r->points.begin(),
                                                 Environment::riverInsertionPoint(*r, 0));
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Add at end")) {
                                r->points.push_back(
                                    Environment::riverInsertionPoint(*r, r->points.size()));
                            }
                            ImGui::EndDisabled();
                            if (r->points.size() > 2 && ImGui::Button("Remove last point")) {
                                r->points.pop_back();
                            }
                            int insertPoint = -1;
                            for (int i = 0; i < int(r->points.size()); ++i) {
                                ImGui::PushID(i);
                                editVector(("Point " + std::to_string(i + 1)).c_str(),
                                           r->points[i],
                                           .1f,
                                           -100000,
                                           100000);
                                ImGui::BeginDisabled(r->points.size() >= 64);
                                if (ImGui::SmallButton("Insert before")) {
                                    insertPoint = i;
                                }
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Insert after")) {
                                    insertPoint = i + 1;
                                }
                                ImGui::EndDisabled();
                                ImGui::PopID();
                            }
                            if (insertPoint >= 0) {
                                r->points.insert(
                                    r->points.begin() + insertPoint,
                                    Environment::riverInsertionPoint(*r, std::size_t(insertPoint)));
                            }
                            ImGui::TreePop();
                        }
                        editorHelp(
                            "Scene: enable curve editing there or here. Drag points on XZ; Ctrl-drag changes height. Add at start/end or insert before/after any point. Shift-click extends the nearest endpoint. Points are local to Transform. No automatic terrain carving, collision or physical fluid simulation.");
                        if (Environment::valid(edited)) {
                            *component = edited;
                        }
                    }
                }
                if (componentID == 22) {
                    if (auto* f = world.tryGet<Fog>(selected);
                        f && componentHeader<Fog>(world, selected, "Fog")) {
                        auto edited = *f;
                        EditorValues::bindDefaults(edited);

                        EditorValues::ColorEdit3("Color", &edited.color.x);
                        EditorValues::DragFloat("Density", &edited.density, .001f, 0, 10);
                        EditorValues::DragFloat(
                            "Start distance", &edited.start, .1f, 0, edited.end - .001f);
                        EditorValues::DragFloat(
                            "End distance", &edited.end, 1, edited.start + .001f, 1000000);
                        if (Fogs::valid(edited)) {
                            *f = edited;
                        }
                        ImGui::TextWrapped(
                            "Global distance fog. First enabled active Fog in entity order is used.");
                    }
                }
                if (componentID == 21) {
                    if (auto* fx = world.tryGet<CameraEffects>(selected);
                        fx && componentHeader<CameraEffects>(world, selected, "CameraEffects")) {
                        if (!world.has<Camera>(selected)) {
                            ImGui::TextWrapped("Add Camera to this object to use effects.");
                        }

                        const int first[]{0, 2, 6, 7, 10, 11, 12, 13, 13, 15, 17};
                        const int last[]{2, 6, 7, 10, 11, 12, 13, 13, 15, 17, 19};
                        for (int i = 1; i < int(CameraFx::boolFields.size()); ++i) {
                            const auto& effect = CameraFx::boolFields[i];
                            const bool effectOpen =
                                ImGui::TreeNode(effect.name,
                                                "%s%s",
                                                effect.label,
                                                fx->*effect.member ? " (on)" : "");
                            ImGui::PushID(effect.name);
                            if (ImGui::BeginPopupContextItem("Effect actions")) {
                                if (ImGui::MenuItem("Reset effect")) {
                                    const CameraEffects defaults;
                                    fx->*effect.member = defaults.*effect.member;
                                    for (int k = first[i - 1]; k < last[i - 1]; ++k) {
                                        const auto field = CameraFx::floatFields[k].member;
                                        fx->*field = defaults.*field;
                                    }
                                }
                                ImGui::EndPopup();
                            }
                            ImGui::PopID();
                            if (effectOpen) {
                                EditorValues::Checkbox("Enabled", &(fx->*effect.member));
                                for (int k = first[i - 1]; k < last[i - 1]; ++k) {
                                    const auto& f = CameraFx::floatFields[k];
                                    if (k == 15) {
                                        int mode = fx->nightVisionMode >= .5f ? 1 : 0;
                                        if (EditorValues::Combo(
                                                "Mode", &mode, "Green\0Infrared\0")) {
                                            fx->nightVisionMode = float(mode);
                                        }
                                    } else {
                                        EditorValues::SliderFloat(
                                            f.label, &(fx->*f.member), f.low, f.high, "%.3f");
                                    }
                                }
                                if (i == 8) {
                                    ImGui::TextWrapped(
                                        "Single-frame FXAA anti-aliasing; no extra controls.");
                                }
                                ImGui::TreePop();
                            }
                        }
                        editorHelp(
                            "Fast OpenGL screen-space effects. Motion blur is camera-only. AO/DOF use opaque depth; transparent surfaces do not write it. AA is FXAA-style, not TAA/MSAA.");
                    }
                }
                if (componentID == 20) {
                    if (auto* terrain = world.tryGet<Terrain>(selected);
                        terrain && componentHeader<Terrain>(world, selected, "Terrain")) {
                        ImGui::TextWrapped("%s",
                                           terrain->asset.empty()
                                               ? "Unsaved terrain"
                                               : std::filesystem::path(terrain->asset)
                                                     .filename()
                                                     .string()
                                                     .c_str());
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip(
                                "%s",
                                std::filesystem::path(terrain->asset).filename().string().c_str());
                            if (ImGui::IsItemHovered() && !terrain->asset.empty()) {
                                ImGui::SetTooltip("%s", terrain->asset.c_str());
                            }
                        }
                        if (inspectorTerrainControls) {
                            inspectorTerrainControls();
                        }
                    }
                }
                if (componentID == 19) {
                    if (auto* shaft = world.tryGet<LightShafts>(selected);
                        shaft && componentHeader<LightShafts>(world, selected, "LightShafts")) {
                        auto edited = *shaft;
                        EditorValues::bindDefaults(edited);

                        editVector("Local direction", edited.direction);
                        EditorValues::ColorEdit3("Shaft color", &edited.color.x);
                        EditorValues::DragFloat("Height", &edited.height, .1f, .01f, 1000);
                        EditorValues::DragFloat("Start width", &edited.width, .01f, .001f, 100);
                        EditorValues::DragFloat("End width", &edited.endWidth, .05f, .001f, 500);
                        EditorValues::DragFloat("Shaft intensity", &edited.intensity, .02f, 0, 100);
                        EditorValues::SliderFloat("Density", &edited.density, 0, 1);
                        EditorValues::SliderFloat("Edge falloff", &edited.falloff, .1f, 8);
                        EditorValues::SliderFloat("Streaks", &edited.streaks, 0, 64);
                        EditorValues::SliderFloat("Start fade", &edited.fade, .01f, 1);
                        EditorValues::DragFloat(
                            "Camera near fade", &edited.nearFade, .05f, .01f, 100);
                        EditorValues::Checkbox("Use baked profile texture",
                                               &edited.useBakedTexture);
                        assetPicker("Profile texture",
                                    edited.texture,
                                    assets,
                                    [](const std::string& p) { return materialTexturePath(p); });
                        static std::string shaftError;
                        ImGui::BeginDisabled(runtime);
                        if (assets && ImGui::Button("Bake profile to PNG")) {
                            try {
                                edited.texture = Shafts::bake(*assets, selected, edited);
                                edited.useBakedTexture = true;
                                shaftError.clear();
                            } catch (const std::exception& e) {
                                shaftError = inspectorError(e);
                            }
                        }
                        ImGui::EndDisabled();
                        if (!shaftError.empty()) {
                            ImGui::TextWrapped("%s", shaftError.c_str());
                        }
                        editorHelp(
                            "Fast depth-tested visual shaft, not raymarched lighting. Profile baking caches edge/streak/fade shading only, not scene occlusion. Rebake after changing profile controls.");
                        try {
                            *shaft = Shafts::parse(Shafts::settings(edited));
                        } catch (const std::exception&) {
                        }
                    }
                }
                if (componentID == 18) {
                    if (auto* laser = world.tryGet<Laser>(selected);
                        laser && componentHeader<Laser>(world, selected, "Laser")) {
                        LaserSettings edited = *laser;
                        EditorValues::bindDefaults(edited);

                        EditorValues::ColorEdit3("Beam color", &edited.color.x);
                        EditorValues::DragFloat("Beam intensity", &edited.intensity, .05f, 0, 100);
                        EditorValues::DragFloat("Beam range", &edited.range, .1f, .01f, 10000);
                        EditorValues::DragFloat(
                            "Core width", &edited.width, .001f, .001f, 10, "%.3f");
                        edited.glowWidth = std::max(edited.width, edited.glowWidth);
                        EditorValues::DragFloat(
                            "Glow width", &edited.glowWidth, .005f, edited.width, 100, "%.3f");
                        EditorValues::DragFloat(
                            "Impact size", &edited.impactSize, .005f, .001f, 100, "%.3f");
                        try {
                            Lasers::parse(Lasers::settings(edited));
                            static_cast<LaserSettings&>(*laser) = edited;
                        } catch (const std::exception&) {
                        }
                        editorHelp(
                            "Local -Z beam stops at the first active collider (excluding itself). Additive glow is depth-tested; no damage or forces are applied.");
                    }
                }
                auto lightInspector = [&](auto tag, const char* title, int kind) {
                    using T = decltype(tag);
                    auto* light = world.tryGet<T>(selected);
                    if (!light || !componentHeader<T>(world, selected, title)) {
                        return;
                    }
                    T edited = *light;
                    EditorValues::bindDefaults(edited);
                    ImGui::PushID(title);
                    if (EditorValues::Combo("Mode", &edited.mode, "Dynamic\0Static\0")) {
                        detachLightBake(world, *light);
                        edited.bake.clear();
                    }
                    ImGui::TextDisabled(edited.mode == 0 ? "Realtime light"
                                        : edited.bake.empty()
                                            ? "Not baked: realtime fallback"
                                            : "Baked snapshot (rebake after edits)");

                    EditorValues::ColorEdit3("Color", &edited.color.x);
                    EditorValues::DragFloat("Intensity", &edited.intensity, .05f, 0, 1000);
                    if (kind != 0) {
                        EditorValues::DragFloat("Range", &edited.range, .1f, .1f, 10000);
                    }
                    if (kind == 2) {
                        assetPicker("Cookie", edited.cookie, assets, [](const std::string& path) {
                            return validLightCookie(path);
                        });
                        if (ImGui::BeginDragDropTarget()) {
                            if (const auto* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                const std::string path = static_cast<const char*>(payload->Data);
                                if (validLightCookie(path)) {
                                    edited.cookie = path;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        if (!edited.cookie.empty()) {
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Clear cookie")) {
                                edited.cookie.clear();
                            }
                        }
                        editorHelp(
                            "Cookie RGB times alpha modulates the cone. Local X/Y orient the projection; rotate the light to roll the image.");
                        EditorValues::DragFloat(
                            "Inner angle", &edited.innerAngle, .1f, 0, edited.outerAngle - .1f);
                        EditorValues::DragFloat(
                            "Outer angle", &edited.outerAngle, .1f, edited.innerAngle + .1f, 85);
                    }
                    EditorValues::DragFloat(kind == 0 ? "Sun angular softness" : "Source radius",
                                            &edited.softness,
                                            .01f,
                                            0,
                                            10,
                                            "%.3f");
                    if (kind != 0 && ImGui::TreeNode("Light LOD")) {
                        EditorValues::Checkbox("Enable distance LOD", &edited.lodEnabled);
                        EditorValues::DragFloat(
                            "Light cull distance", &edited.lodDistance, 1, 1, 1000000, "%.1f m");
                        EditorValues::DragFloat("Shadow cull distance",
                                                &edited.lodShadowDistance,
                                                1,
                                                1,
                                                1000000,
                                                "%.1f m");
                        ImGui::TextWrapped(
                            "Distances start outside the light range sphere. Far lights fade out; shadow quality drops at 50%% and 75%% of the shadow distance.");
                        ImGui::TreePop();
                    }
                    if (kind != 0 && edited.mode == 1 && !edited.bake.empty()) {
                        ImGui::TextDisabled(
                            "Baked-only when its manifest and direct atlases are available.");
                        editorHelp(
                            "Accepted static point/spot bakes do not emit realtime light or specular and do not cast realtime shadows. Dynamic objects are not illuminated by these baked-only sources. Clear the bake or use Dynamic mode for realtime lighting.");
                    }
                    EditorValues::Checkbox("Cast dynamic shadows", &edited.shadows);
                    EditorValues::Combo("Shadow quality",
                                        &edited.shadowQuality,
                                        "Off\0Low (256)\0Medium (512)\0High (1024)\0");
                    if (kind == 0) {
                        EditorValues::DragFloat(
                            "Shadow coverage", &edited.shadowDistance, .5f, 1, 1000);
                    }
                    EditorValues::DragFloat(
                        "Shadow bias", &edited.shadowBias, .0001f, 0, .05f, "%.4f");
                    ImGui::TextWrapped(
                        "Emission follows local -Z. Shadow maps use a shared 12-layer budget; a point light uses six layers.");
                    if (validLight(edited)) {
                        *light = edited;
                    }
                    ImGui::PopID();
                };
                if (auto* o = world.tryGet<NavMeshObstacle>(selected);
                    componentID == 30 && o &&
                    componentHeader<NavMeshObstacle>(world, selected, "NavMeshObstacle")) {
                    auto edited = *o;

                    editVector("Size", edited.size, .05f, .01f, 10000);
                    editVector("Center", edited.center);
                    try {
                        *o = Navigation::parseObstacle(Navigation::obstacleSettings(edited));
                    } catch (const std::exception&) {
                    }
                    editorHelp(
                        "Dynamic box avoidance on baked navmesh. Rotation uses a conservative world AABB. Excluded from static navigation bake. Up to 32 obstacles per detour query; spawn agents outside obstacles.");
                }

                if (auto* a = world.tryGet<NavMeshAgent>(selected);
                    componentID == 29 && a &&
                    componentHeader<NavMeshAgent>(world, selected, "NavMeshAgent")) {

                    EditorValues::SliderFloat("Speed", &a->speed, 0, 100);
                    EditorValues::DragFloat("Height offset",
                                            &a->heightOffset,
                                            .01f,
                                            -1000,
                                            1000,
                                            "%.3f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip(
                            "Pivot height above the navmesh in world units. For a centered model, use half its height.");
                    }
                    EditorValues::Checkbox("Rotate toward movement", &a->updateRotation);
                    EditorValues::SliderFloat("Angular speed", &a->angularSpeed, 0, 3600);
                    EditorValues::SliderFloat("Stopping distance", &a->stoppingDistance, .01f, 10);
                    editorHelp(
                        "Bake in Windows > Navigation. Height offset lifts a centered model above its navigation surface. NavMeshObstacle boxes support bounded dynamic detours.");
                    ImGui::Text("Status: %s", a->status.c_str());
                    if (runtime) {
                        ImGui::Checkbox("Stopped", &a->stopped);
                        editVector("Destination", a->destination);
                        if (ImGui::Button("Navigate")) {
                            a->requested = a->pathPending = true;
                            a->stopped = false;
                            a->status = "Pending";
                        }
                        ImGui::Text("Remaining: %.2f m", a->remainingDistance);
                    }
                }
                if (auto* c = world.tryGet<TPSCamera>(selected);
                    componentID == 28 && c &&
                    componentHeader<TPSCamera>(world, selected, "TPSCamera")) {

                    if (referencePicker("Follow target (None = parent)",
                                        world,
                                        c->target,
                                        "Transform",
                                        [&](Entity e) {
                                            auto ancestor = e;
                                            for (unsigned depth = 0;
                                                 world.alive(ancestor) && depth < 128;
                                                 ++depth) {
                                                if (ancestor == selected) {
                                                    return false;
                                                }
                                                ancestor = getParent(world, ancestor);
                                            }
                                            return !world.alive(ancestor);
                                        })) {
                        c->initialized = false;
                    }
                    editVector("Target offset", c->offset);
                    EditorValues::Checkbox("Mouse orbit", &c->mouseLook);
                    EditorValues::Checkbox("Lock mouse in Play", &c->lockMouse);
                    EditorValues::Checkbox("Collision avoidance", &c->collision);
                    EditorValues::DragFloat(
                        "Min distance", &c->minDistance, .05f, .05f, c->maxDistance);
                    EditorValues::DragFloat(
                        "Max distance", &c->maxDistance, .1f, c->minDistance, 1000);
                    c->distance = std::clamp(c->distance, c->minDistance, c->maxDistance);
                    EditorValues::SliderFloat(
                        "Distance", &c->distance, c->minDistance, c->maxDistance);
                    EditorValues::DragFloat("Yaw", &c->yaw, .5f, -100000, 100000);
                    EditorValues::SliderFloat("Min pitch", &c->minPitch, -89, c->maxPitch);
                    EditorValues::SliderFloat("Max pitch", &c->maxPitch, c->minPitch, 89);
                    c->pitch = std::clamp(c->pitch, c->minPitch, c->maxPitch);
                    EditorValues::SliderFloat("Pitch", &c->pitch, c->minPitch, c->maxPitch);
                    EditorValues::SliderFloat("Sensitivity", &c->sensitivity, 0, 10);
                    EditorValues::SliderFloat("Zoom speed", &c->zoomSpeed, 0, 20);
                    EditorValues::SliderFloat("Smoothing", &c->smoothing, 0, 100);
                    EditorValues::SliderFloat("Shoulder", &c->shoulder, -10, 10);
                    EditorValues::SliderFloat("Collision radius", &c->collisionRadius, .02f, 5);
                    editorHelp(
                        "Play: hold right mouse (or lock cursor) to orbit, wheel to zoom. Requires a target or Transform parent. Use a separate camera object; sphere casts need colliders.");
                }
                if (auto* sky = world.tryGet<Skybox>(selected);
                    componentID == 12 && sky &&
                    componentHeader<Skybox>(world, selected, "Skybox")) {

                    EditorValues::Combo("Skybox type", &sky->type, "Cubemap asset\0HDR panorama\0");
                    EditorValues::ColorEdit3("Skybox color", &sky->color.x);
                    EditorValues::Checkbox("Affect environment", &sky->affectEnvironment);
                    EditorValues::SliderFloat(
                        "Environment intensity", &sky->environmentIntensity, 0, 5);
                    editorHelp("Sky-colored ambient light; not shadowed GI.");
                    auto slot = [&](const char* label, std::string& path, bool hdr) {
                        ImGui::PushID(label);
                        assetPicker(label, path, assets, [&](const std::string& file) {
                            return hdr ? skyboxHDRPath(file) : cubemapAsset(file);
                        });
                        if (ImGui::BeginDragDropTarget()) {
                            if (const auto* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                                std::string value = static_cast<const char*>(payload->Data);
                                if (!value.empty() &&
                                    (hdr ? skyboxHDRPath(value) : cubemapAsset(value))) {
                                    path = value;
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                        ImGui::PopID();
                    };
                    if (sky->type == 1) {
                        slot("HDR panorama", sky->hdr, true);

                        ImGui::TextDisabled(
                            "Packed GPU HDR: 4 bytes/pixel instead of 6; reduced precision, source unchanged.");
                    } else {
                        slot("Cubemap asset", sky->cubemap, false);
                    }
                }
                if (componentID == 9) {
                    lightInspector(DirectionalLight{}, "DirectionalLight", 0);
                }
                if (componentID == 10) {
                    lightInspector(PointLight{}, "PointLight", 1);
                }
                if (componentID == 11) {
                    lightInspector(SpotLight{}, "SpotLight", 2);
                }
                if (auto* listener = world.tryGet<AudioListener>(selected);
                    componentID == 8 && listener &&
                    componentHeader<AudioListener>(world, selected, "AudioListener")) {

                    editorHelp(
                        "Receives audio at this object's world position. With multiple enabled listeners, the lowest entity ID is used.");
                }
                if (auto* a = world.tryGet<AudioSource>(selected);
                    componentID == 7 && a &&
                    componentHeader<AudioSource>(world, selected, "AudioSource")) {
                    assetPicker("Audio clip", a->clip, assets, [](const std::string& path) {
                        return audioAsset(path);
                    });
                    if (ImGui::BeginDragDropTarget()) {
                        if (auto* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                            std::string path = static_cast<const char*>(payload->Data);
                            if (audioAsset(path)) {
                                a->clip = path;
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    EditorValues::SliderFloat(
                        "Volume", &a->volume, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::SliderFloat(
                        "Pitch", &a->pitch, .1f, 4, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::SliderFloat(
                        "Pan", &a->pan, -1, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::DragFloat("Max Distance",
                                            &a->distance,
                                            .1f,
                                            0,
                                            10000,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::SliderFloat(
                        "Spatial Blend", &a->blend, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::Checkbox("Looping", &a->looping);
                    EditorValues::Checkbox("Mute", &a->muted);
                    EditorValues::Checkbox("Play on start", &a->playOnStart);
                    ImGui::TextUnformatted(a->isPlaying()                           ? "Playing"
                                           : a->state == AudioSource::State::Paused ? "Paused"
                                                                                    : "Stopped");
                }

                if (auto* c = world.tryGet<CharacterController>(selected);
                    componentID == 13 && c &&
                    componentHeader<CharacterController>(world, selected, "CharacterController")) {
                    EditorValues::DragFloat(
                        "Move speed", &c->speed, .1f, 0, 100, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::DragFloat("Sprint multiplier",
                                            &c->sprintMultiplier,
                                            .05f,
                                            1,
                                            10,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::DragFloat("Jump speed",
                                            &c->jumpSpeed,
                                            .1f,
                                            0,
                                            100,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::Checkbox("Can move", &c->canMove);
                    ImGui::SameLine();
                    EditorValues::Checkbox("Can jump", &c->canJump);
                    ImGui::SameLine();
                    EditorValues::Checkbox("Can sprint", &c->canSprint);
                }
                if (auto* f = world.tryGet<FPSCamera>(selected);
                    componentID == 14 && f &&
                    componentHeader<FPSCamera>(world, selected, "FPSCamera")) {
                    EditorValues::Checkbox("Freecam", &f->isFreecam);
                    EditorValues::Checkbox("Mouse look", &f->mouseLook);
                    EditorValues::DragFloat("Look sensitivity",
                                            &f->sensitivity,
                                            .01f,
                                            .01f,
                                            5,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    EditorValues::DragFloat("Freecam speed",
                                            &f->speed,
                                            .1f,
                                            0,
                                            100,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    editorHelp(
                        "Inherits Camera settings. An unparented freecam uses WASD, Q/E while Game input is focused. Mouse look requires a locked cursor.");
                }
                if (auto* ray = world.tryGet<Raycast>(selected);
                    componentID == 15 && ray &&
                    componentHeader<Raycast>(world, selected, "Raycast")) {
                    EditorValues::Combo("Query type", &ray->type, "Line\0LineOfSight\0Sphere\0");
                    editVector("Origin offset", ray->offset);
                    EditorValues::DragFloat("Distance",
                                            &ray->distance,
                                            .1f,
                                            .01f,
                                            10000,
                                            "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
                    if (ray->type == 2) {
                        EditorValues::DragFloat("Radius",
                                                &ray->radius,
                                                .1f,
                                                .01f,
                                                10000,
                                                "%.2f",
                                                ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (ray->type == 1) {
                        EditorValues::SliderFloat("Fan angle", &ray->angle, 1, 360);
                        EditorValues::SliderInt("Fan samples", &ray->samples, 2, 181);
                    }
                    EditorValues::Checkbox("Include triggers", &ray->includeTriggers);
                    if (ImGui::TreeNode("Query layers")) {
                        for (int i = 0; i < 32; ++i) {
                            if (!LayerSettings::names[i].empty()) {
                                bool enabled = ray->layerMask & (1u << i);
                                if (EditorValues::Checkbox(LayerSettings::names[i].c_str(),
                                                           &enabled)) {
                                    if (enabled) {
                                        ray->layerMask |= 1u << i;
                                    } else {
                                        ray->layerMask &= ~(1u << i);
                                    }
                                }
                            }
                        }
                        ImGui::TreePop();
                    }
                }
            }
            if (auto* a = world.tryGet<Animation>(selected);
                a && !world.has<Animator>(selected) &&
                componentHeader<Animation>(world, selected, "Animation")) {
                assetPicker("Animation clip", a->clip, assets, [](const std::string& path) {
                    return animationAsset(path);
                });
                EditorValues::Checkbox("Loop", &a->loop);
                EditorValues::Checkbox("Play on start", &a->playOnStart);
                if (ImGui::Button("Play##Animation")) {
                    a->request(AnimationAction::Play);
                }
                ImGui::SameLine();
                if (ImGui::Button("Stop##Animation")) {
                    a->request(AnimationAction::Stop);
                }
                ImGui::SameLine();
                if (ImGui::Button("Pause##Animation")) {
                    a->request(AnimationAction::Pause);
                }
                ImGui::SameLine();
                if (ImGui::Button("Resume##Animation")) {
                    a->request(AnimationAction::Resume);
                }
                ImGui::SameLine();
                if (ImGui::Button("Reset##Animation")) {
                    a->request(AnimationAction::Reset);
                }
                static std::string fadeTarget;
                static float fadeSeconds = .25f;
                assetPicker("Cross-fade target", fadeTarget, assets, [](const std::string& p) {
                    return animationAsset(p);
                });
                EditorValues::DragFloat("Cross-fade seconds",
                                        &fadeSeconds,
                                        .01f,
                                        0,
                                        3600,
                                        "%.2f",
                                        ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::Button("Cross-fade##Animation") && !fadeTarget.empty()) {
                    a->request(AnimationAction::CrossFade, fadeTarget, fadeSeconds);
                }
                ImGui::Text("%s - %.3f seconds",
                            a->isPlaying ? "Playing"
                            : a->paused  ? "Paused"
                                         : "Stopped",
                            a->time);
                if (!a->error.empty()) {
                    ImGui::TextWrapped("%s", a->error.c_str());
                }
                ImGui::TextDisabled(
                    "Author .leanim clips in Windows > Animation. Runtime controls require Play mode.");
            }
            // A window-wide fallback lets scripts be attached without first
            // creating an empty component. Specific field targets take priority.

            int removeScriptIndex = -1;
            if (auto* scripts = world.tryGet<LuauScript>(selected)) {
                const auto slots = scriptSlots(*scripts);
                for (std::size_t scriptIndex = 0; scriptIndex < slots.size(); ++scriptIndex) {
                    auto* script = slots[scriptIndex];
                    if (script->path.empty()) {
                        continue;
                    }
                    ImGui::PushID(static_cast<int>(scriptIndex));
                    const auto title =
                        std::filesystem::path(script->path).stem().string() + " (Script)";
                    const bool scriptOpen =
                        ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
                    bool removeScript = false;
                    if (ImGui::BeginPopupContextItem("Script actions")) {
                        if (ImGui::MenuItem(script->enabled ? "Disable" : "Enable")) {
                            script->enabled = !script->enabled;
                        }
                        ImGui::Separator();
                        removeScript = ImGui::MenuItem("Remove");
                        ImGui::EndPopup();
                    }
                    if (scriptOpen && !removeScript) {
                        ImGui::TextDisabled("%s", script->path.c_str());
                        if (ImGui::Button("Open script")) {
                            inspectorScriptEditRequest = script->path;
                        }
                        const auto cacheKey =
                            assets ? (assets->root / script->path).generic_string() : script->path;
                        if (scriptInspectorCaches.size() > 1024) {
                            scriptInspectorCaches.clear();
                        }
                        auto& cache = scriptInspectorCaches[cacheKey];
                        auto& scriptFieldDeclarations = cache.declarations;
                        auto& scriptFieldAssetTypes = cache.assetTypes;
                        auto& scriptFieldPath = cache.path;
                        auto& scriptFieldError = cache.error;
                        auto& scriptFieldStamp = cache.stamp;
                        auto& scriptFieldBytes = cache.bytes;
                        auto& scriptFieldChecked = cache.checked;
                        const auto declarationPath =
                            assets && !script->path.empty()
                                ? (assets->root / script->path).generic_string()
                                : std::string{};
                        const auto now = std::chrono::steady_clock::now();
                        const bool changedScript = scriptFieldPath != declarationPath;
                        if (changedScript) {
                            scriptFieldDeclarations.clear();
                            scriptFieldAssetTypes.clear();
                            scriptFieldError.clear();
                            scriptFieldPath = declarationPath;
                            scriptFieldChecked = {};
                        }
                        if (assets && !script->path.empty() &&
                            (changedScript ||
                             now - scriptFieldChecked > std::chrono::milliseconds(500))) {
                            scriptFieldChecked = now;
                            try {
                                const auto path = assets->resolve(script->path);
                                const auto stamp = std::filesystem::last_write_time(path);
                                const auto bytes = std::filesystem::file_size(path);
                                if (changedScript || !scriptFieldError.empty() ||
                                    stamp != scriptFieldStamp || bytes != scriptFieldBytes) {
                                    if (bytes > 64 * 1024) {
                                        throw std::runtime_error("Script too large");
                                    }
                                    std::ifstream file(path, std::ios::binary);
                                    if (!file) {
                                        throw std::runtime_error("Cannot open script");
                                    }
                                    std::string source(static_cast<std::size_t>(bytes), '\0');
                                    file.read(source.data(), std::streamsize(source.size()));
                                    if (!file || file.peek() != std::char_traits<char>::eof()) {
                                        throw std::runtime_error(
                                            "Script changed while reading; retrying");
                                    }
                                    auto declarations = LuauRuntime::inspectFields(source);
                                    std::vector<LegacyExportField> metadata;
                                    syncScriptExports(source, metadata);
                                    std::map<std::string, std::string> assetTypes;
                                    for (const auto& field : metadata) {
                                        if (exportAssetType(field.type)) {
                                            assetTypes[field.name] = field.type;
                                        }
                                    }
                                    scriptFieldDeclarations = std::move(declarations);
                                    scriptFieldAssetTypes = std::move(assetTypes);
                                    scriptFieldStamp = stamp;
                                    scriptFieldBytes = bytes;
                                    scriptFieldError.clear();
                                }
                            } catch (const std::exception& e) {
                                scriptFieldError = inspectorError(e);
                            }
                        }
                        if (!scriptFieldError.empty()) {
                            ImGui::TextWrapped("%s", scriptFieldError.c_str());
                        }
                        // Source defaults are visible immediately but remain source-owned
                        // until an actual edit creates an instance value.
                        if (scriptFieldError.empty()) {
                            for (auto it = script->fields.begin(); it != script->fields.end();) {
                                const auto declaration = scriptFieldDeclarations.find(it->first);
                                if (declaration != scriptFieldDeclarations.end() &&
                                    !compatibleScriptField(declaration->second, it->second)) {
                                    it = script->fields.erase(it); // Source changed the field type.
                                } else {
                                    ++it;
                                }
                            }
                        }
                        auto displayedFields = scriptFieldDeclarations;
                        for (const auto& entry : script->fields) {
                            if (!displayedFields.count(entry.first) ||
                                compatibleScriptField(displayedFields.at(entry.first),
                                                      entry.second)) {
                                displayedFields[entry.first] = entry.second;
                            }
                        }
                        for (auto it = displayedFields.begin(); it != displayedFields.end(); ++it) {
                            ImGui::PushID(it->first.c_str());
                            const auto originalValue = it->second;
                            ImGui::BeginGroup();
                            std::visit(
                                [&](auto& value) {
                                    using T = std::decay_t<decltype(value)>;
                                    if constexpr (std::is_same_v<T, bool>) {
                                        EditorValues::Checkbox(it->first.c_str(), &value);
                                    } else if constexpr (std::is_same_v<T, int>) {
                                        ImGui::InputInt(it->first.c_str(), &value);
                                    } else if constexpr (std::is_same_v<T, float>) {
                                        EditorValues::DragFloat(it->first.c_str(), &value, .02f);
                                    } else if constexpr (std::is_same_v<T, Vec3>) {
                                        editVector(it->first.c_str(), value);
                                    } else if constexpr (std::is_same_v<T, ScriptReference>) {
                                        referencePicker(
                                            it->first.c_str(), world, value.entity, value.type);
                                    } else {
                                        const auto assetType =
                                            scriptFieldAssetTypes.find(it->first);
                                        if (assetType != scriptFieldAssetTypes.end() &&
                                            scriptFieldPath == declarationPath) {
                                            assetPicker(it->first.c_str(),
                                                        value,
                                                        assets,
                                                        [&](const std::string& path) {
                                                            return exportAssetValueValid(
                                                                assetType->second, path);
                                                        });
                                        } else {
                                            char text[4097]{};
                                            std::snprintf(text, sizeof(text), "%s", value.c_str());
                                            if (EditorValues::InputText(
                                                    it->first.c_str(), text, sizeof(text))) {
                                                value = text;
                                            }
                                            assetDropTarget(value, assets, [](const std::string&) {
                                                return true;
                                            });
                                            if (ImGui::IsItemHovered()) {
                                                ImGui::SetTooltip(
                                                    "Drop an asset, script or prefab path; pass prefab strings to spawn()");
                                            }
                                        }
                                    }
                                },
                                it->second);
                            ImGui::EndGroup();
                            if (!sameScriptField(originalValue, it->second)) {
                                script->fields[it->first] = it->second;
                            }
                            if (ImGui::BeginPopupContextItem("Field actions")) {
                                if (ImGui::MenuItem("Reset to source default",
                                                    nullptr,
                                                    false,
                                                    script->fields.count(it->first) != 0)) {
                                    script->fields.erase(it->first);
                                }
                                ImGui::EndPopup();
                            }
                            ImGui::PopID();
                        }
                    }
                    if (removeScript) {
                        removeScriptIndex = static_cast<int>(scriptIndex);
                    }
                    ImGui::PopID();
                }
            }
            if (removeScriptIndex >= 0) {
                removeScriptSlot(world, selected, static_cast<std::size_t>(removeScriptIndex));
            }
            if (ImGui::Button("Add Component")) {
                ImGui::OpenPopup("AddComponent");
            }
            if (ImGui::BeginPopup("AddComponent")) {
                if (!world.has<Canvas>(selected) && ImGui::MenuItem("Canvas")) {
                    world.add(selected, Canvas{});
                }
                if (!world.has<Wind>(selected) && ImGui::MenuItem("Wind")) {
                    world.add(selected, Wind{});
                }
                if (!world.has<Timer>(selected) && ImGui::MenuItem("Timer")) {
                    world.add(selected, Timer{});
                }

                if (assets && ImGui::BeginMenu("Scripts")) {
                    auto paths = assets->files();
                    paths.erase(std::remove_if(paths.begin(),
                                               paths.end(),
                                               [](const auto& p) { return !scriptSourcePath(p); }),
                                paths.end());
                    std::sort(paths.begin(), paths.end(), [](const auto& a, const auto& b) {
                        auto x = std::filesystem::path(a).stem().string(),
                             y = std::filesystem::path(b).stem().string();
                        for (auto& c : x) {
                            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        }
                        for (auto& c : y) {
                            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        }
                        return x == y ? a < b : x < y;
                    });
                    if (paths.empty()) {
                        ImGui::TextDisabled("No scripts in Assets");
                    }
                    for (const auto& path : paths) {
                        bool attached = false;
                        if (const auto* scripts = world.tryGet<LuauScript>(selected)) {
                            for (const auto* item : scriptSlots(*scripts)) {
                                attached |= std::filesystem::path(item->path).stem() ==
                                            std::filesystem::path(path).stem();
                            }
                        }
                        const auto label =
                            std::filesystem::path(path).stem().string() + "##" + path;
                        if (ImGui::MenuItem(label.c_str(), nullptr, attached, !attached)) {
                            attachScript(world, selected, path);
                        }
                        if (ImGui::IsItemHovered()) {
                            ImGui::SetTooltip("%s", path.c_str());
                        }
                    }
                    ImGui::EndMenu();
                }

                if (!world.has<Animator>(selected) && ImGui::MenuItem("Animator")) {
                    world.add(selected, Animator{});
                }
                if (!world.has<Animation>(selected) && ImGui::MenuItem("Animation")) {
                    world.add(selected, Animation{});
                }
                if (ImGui::BeginMenu("Audio")) {
                    if (!world.has<AudioListener>(selected) && ImGui::MenuItem("Audio Listener")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, AudioListener{});
                    }
                    if (!world.has<AudioSource>(selected) && ImGui::MenuItem("Audio Source")) {
                        world.add(selected, AudioSource{});
                    }
                    ImGui::EndMenu();
                }
                if (!world.has<BoneAttachment>(selected) && ImGui::MenuItem("Bone Attachment")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, BoneAttachment{});
                }

                if (!world.has<CameraEffects>(selected) && ImGui::MenuItem("Camera Effects")) {
                    world.add(selected, CameraEffects{});
                }
                if (ImGui::BeginMenu("Camera")) {
                    if (!world.has<Recoil>(selected) && ImGui::MenuItem("Recoil")) {
                        world.add(selected, Recoil{});
                    }

                    if (!world.has<Camera>(selected) && ImGui::MenuItem("Camera")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, Camera{});
                    }
                    if (!world.has<FPSCamera>(selected) && !world.has<TPSCamera>(selected) &&
                        ImGui::MenuItem("FPS Camera")) {
                        addFPSCamera(world, selected);
                    }
                    if (!world.has<TPSCamera>(selected) && !world.has<FPSCamera>(selected) &&
                        ImGui::MenuItem("TPS Camera")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        if (!world.has<Camera>(selected)) {
                            world.add(selected, Camera{});
                        }
                        world.add(selected, TPSCamera{});
                        world.get<Camera>(selected).tracking = false;
                        world.get<Camera>(selected).following = false;
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Collider", !world.has<Collider>(selected))) {
                    const char* names[]{"Box", "Sphere", "Capsule", "Cone", "Mesh"};
                    const int order[]{0, 2, 3, 4, 1};
                    for (int shape : order) {
                        if (ImGui::MenuItem(names[shape])) {
                            if (!world.has<Transform>(selected)) {
                                world.add(selected, Transform{});
                            }
                            Collider collider;
                            collider.shape = static_cast<ColliderShape>(shape);
                            world.add(selected, collider);
                        }
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Environment")) {
                    if (!world.has<CloudSystem>(selected) && ImGui::MenuItem("Clouds")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{{0, 20, 0}});
                        }
                        world.add(selected, CloudSystem{});
                    }
                    if (!world.has<Fog>(selected) && ImGui::MenuItem("Fog")) {
                        world.add(selected, Fog{});
                    }
                    if (!world.has<River>(selected) && !world.has<Water>(selected) &&
                        ImGui::MenuItem("River")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, River{});
                    }
                    if (!world.has<Skybox>(selected) && ImGui::MenuItem("Skybox")) {
                        world.add(selected, Skybox{});
                    }
                    if (!world.has<Terrain>(selected) && ImGui::MenuItem("Terrain")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, Terrain{});
                    }
                    if (!world.has<Water>(selected) && !world.has<River>(selected) &&
                        ImGui::MenuItem("Water")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, Water{});
                    }
                    ImGui::EndMenu();
                }

                if (!world.has<NavMeshObstacle>(selected) && ImGui::MenuItem("NavMeshObstacle")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, NavMeshObstacle{});
                }
                if (!world.has<NavMeshAgent>(selected) && ImGui::MenuItem("Navmesh Agent")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, NavMeshAgent{});
                }
                if (!world.has<Laser>(selected) && ImGui::MenuItem("Laser")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, Laser{});
                }

                if (ImGui::BeginMenu("Lights")) {
                    if (!world.has<DirectionalLight>(selected) &&
                        ImGui::MenuItem("DirectionalLight")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, DirectionalLight{});
                    }
                    if (!world.has<PointLight>(selected) && ImGui::MenuItem("PointLight")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, PointLight{});
                    }
                    if (!world.has<SpotLight>(selected) && ImGui::MenuItem("SpotLight")) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, SpotLight{});
                    }
                    ImGui::EndMenu();
                }
                if (!world.has<Decal>(selected) && ImGui::MenuItem("Decal")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, Decal{});
                }
                if (!world.has<LightShafts>(selected) && ImGui::MenuItem("LightShafts")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, LightShafts{});
                }
                if (!world.has<MeshRenderer>(selected) && ImGui::MenuItem("MeshRenderer")) {
                    world.add(selected, MeshRenderer{meshes[0]});
                }
                if (!world.has<ParticleSystem>(selected) && ImGui::MenuItem("Particle System")) {
                    try {
                        ParticleSystem value;
                        value.prepareStorage();
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, std::move(value));
                        componentAllocationError.clear();
                    } catch (const std::exception& e) {
                        componentAllocationError = inspectorError(e);
                    }
                }
                if (ImGui::BeginMenu("Physics")) {
                    if (!world.has<CharacterController>(selected) &&
                        ImGui::MenuItem("Character Controller",
                                        nullptr,
                                        false,
                                        !world.has<Vehicle>(selected))) {
                        addCharacterController(world, selected);
                    }
                    if (!world.has<RigidBody>(selected) &&
                        ImGui::MenuItem("Rigidbody",
                                        nullptr,
                                        false,
                                        !world.has<CharacterController>(selected))) {
                        if (!world.has<Transform>(selected)) {
                            world.add(selected, Transform{});
                        }
                        world.add(selected, RigidBody{});
                    }
                    ImGui::EndMenu();
                }
                if (!world.has<Raycast>(selected) && ImGui::MenuItem("Raycast")) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    world.add(selected, Raycast{});
                }
                if (!world.has<Transform>(selected) && ImGui::MenuItem("Transform")) {
                    world.add(selected, Transform{});
                }
                if (!world.has<Vehicle>(selected) &&
                    ImGui::MenuItem(
                        "Vehicle", nullptr, false, !world.has<CharacterController>(selected))) {
                    if (!world.has<Transform>(selected)) {
                        world.add(selected, Transform{});
                    }
                    if (!world.has<RigidBody>(selected)) {
                        RigidBody rb;
                        rb.mass = 1000;
                        world.add(selected, rb);
                    }
                    if (!world.has<Collider>(selected)) {
                        Collider c;
                        c.size = {1.8f, .6f, 4.f};
                        world.add(selected, c);
                    }
                    world.add(selected, Vehicle{});
                }
                ImGui::EndPopup();
            }
            if (!runtime && assets &&
                ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->InnerRect,
                                                 ImGui::GetID("Attach script"))) {
                if (const auto* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
                    const auto* path = static_cast<const char*>(payload->Data);
                    if (path && payload->DataSize > 0 && payload->DataSize <= 4097 &&
                        path[payload->DataSize - 1] == '\0') {
                        attachScript(world, selected, path);
                    }
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::EndDisabled();
            ImGui::PopID();
        }
    }
    EditorValues::setDefaultObject(nullptr, nullptr, 0);
    ImGui::End();
}
