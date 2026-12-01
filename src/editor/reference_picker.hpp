#pragma once
#include "core/hierarchy.hpp"
#include "scripting/luau_exports.hpp"
#include <functional>
#include <imgui.h>
#include <unordered_map>
#include <unordered_set>

// These are Inspector drag/reorder IDs, not scripting token IDs.
inline const char* inspectorComponentName(int type) {
    static constexpr const char* names[]{"Transform",
                                         "RigidBody",
                                         "Collider",
                                         "MeshRenderer",
                                         "ObjectName",
                                         "LuauScript",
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
                                         "",
                                         "Decal",
                                         "Recoil",
                                         "Timer"};
    return type >= 0 && type < int(std::size(names)) ? names[type] : "";
}
inline bool referenceCandidate(World& world,
                               Entity entity,
                               const std::string& type,
                               const std::function<bool(Entity)>& extra = {}) {
    return world.alive(entity) && exportHasComponent(world, entity, type) &&
           (!extra || extra(entity));
}

// Shared drop zone + click-to-browse hierarchy. Nonmatching ancestors are visible
// only as dim navigation context; they cannot be assigned to a typed field.
inline bool referencePicker(const char* label,
                            World& world,
                            Entity& value,
                            const std::string& type = "GameObject",
                            const std::function<bool(Entity)>& extra = {}) {
    ImGui::PushID(label);
    bool changed = false;
    const bool assigned = world.alive(value);
    const auto* name = assigned ? world.tryGet<ObjectName>(value) : nullptr;
    const std::string preview = assigned ? (name ? name->value : "GameObject") : "None";
    ImGui::TextUnformatted(label);
    const std::string text = preview + " (" + type + ")###Reference";
    if (ImGui::Button(text.c_str(), {std::max(1.f, ImGui::GetContentRegionAvail().x), 0})) {
        ImGui::OpenPopup("Choose reference");
    }
    if (ImGui::BeginDragDropTarget()) {
        auto accept = [&](Entity candidate) {
            if (referenceCandidate(world, candidate, type, extra)) {
                value = candidate;
                changed = true;
            }
        };
        if (const auto* payload = ImGui::AcceptDragDropPayload("LEVEL_OBJECT")) {
            if (payload->Data && payload->DataSize == sizeof(Entity)) {
                accept(*static_cast<const Entity*>(payload->Data));
            }
        }
        if (const auto* payload = ImGui::AcceptDragDropPayload("EDITOR_COMPONENT")) {
            if (payload->Data && payload->DataSize == sizeof(EditorComponentPayload)) {
                const auto& component = *static_cast<const EditorComponentPayload*>(payload->Data);
                const auto* draggedType = inspectorComponentName(component.type);
                if (*draggedType && (type == "GameObject" || type == draggedType) &&
                    exportHasComponent(world, component.entity, draggedType)) {
                    accept(component.entity);
                }
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Drop a GameObject or matching component. Click to browse the hierarchy.");
    }
    ImGui::SetNextWindowSize({380, 420}, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("Choose reference")) {
        static ImGuiTextFilter search;
        if (ImGui::IsWindowAppearing()) {
            search.Clear();
            ImGui::SetKeyboardFocusHere();
        }
        search.Draw("Search", -1);
        if (ImGui::Selectable("None (clear assignment)", !assigned)) {
            value = {};
            changed = true;
        }
        ImGui::Separator();
        auto key = [](Entity e) { return (std::uint64_t(e.generation) << 32) | e.index; };
        const auto entities = world.entities();
        std::unordered_map<std::uint64_t, std::vector<Entity>> children;
        std::unordered_set<std::uint64_t> matching, visible, visited;
        for (auto e : entities) {
            children[key(getParent(world, e))].push_back(e);
            const auto* objectName = world.tryGet<ObjectName>(e);
            const std::string fallback = "GameObject " + std::to_string(e.index);
            if (referenceCandidate(world, e, type, extra) &&
                search.PassFilter(objectName ? objectName->value.c_str() : fallback.c_str())) {
                matching.insert(key(e));
                auto ancestor = e;
                for (std::size_t depth = 0; world.alive(ancestor) && depth < entities.size();
                     ++depth) {
                    if (!visible.insert(key(ancestor)).second) {
                        break;
                    }
                    ancestor = getParent(world, ancestor);
                }
            }
        }
        ImGui::BeginChild("Reference hierarchy", {0, 0});
        auto draw = [&](auto&& draw, Entity e, unsigned depth) -> void {
            if (depth > 128 || !visible.count(key(e)) || !visited.insert(key(e)).second) {
                return;
            }
            ImGui::PushID(int(e.index));
            ImGui::PushID(int(e.generation));
            const auto* objectName = world.tryGet<ObjectName>(e);
            const std::string fallback = "GameObject " + std::to_string(e.index);
            const bool canSelect = matching.count(key(e));
            bool hasChildren = false;
            for (auto child : children[key(e)]) {
                hasChildren |= visible.count(key(child)) != 0;
            }
            ImGuiTreeNodeFlags flags =
                ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (!hasChildren) {
                flags |= ImGuiTreeNodeFlags_Leaf;
            }
            if (value == e) {
                flags |= ImGuiTreeNodeFlags_Selected;
            }
            if (search.IsActive()) {
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            }
            if (!canSelect) {
                ImGui::PushStyleColor(ImGuiCol_Text,
                                      ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            }
            const bool open = ImGui::TreeNodeEx(
                "Object", flags, "%s", objectName ? objectName->value.c_str() : fallback.c_str());
            if (!canSelect) {
                ImGui::PopStyleColor();
            }
            if (canSelect && ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                value = e;
                changed = true;
                ImGui::CloseCurrentPopup();
            }
            if (open) {
                for (auto child : children[key(e)]) {
                    draw(draw, child, depth + 1);
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
            ImGui::PopID();
        };
        for (auto e : entities) {
            const auto parent = getParent(world, e);
            if (!world.alive(parent) || !visible.count(key(parent))) {
                draw(draw, e, 0);
            }
        }
        if (matching.empty()) {
            ImGui::TextDisabled("No matching objects");
        }
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}
