#pragma once
#include "animation/animator_controller.hpp"

#include "assets/assets.hpp"
#include "core/components.hpp"
#include "core/ecs.hpp"
#include "core/hierarchy.hpp"
#include "editor/create_menu.hpp"
#include "editor/editor_layout.hpp"
#include "editor/selection.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <imgui.h>
#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct LevelObject {
    Entity entity;
    std::string name;
    bool hasCollider;
};

inline unsigned hierarchyExpansionEpoch = 0;
inline void resetHierarchyExpansion() {
    ++hierarchyExpansionEpoch;
}
inline std::vector<LevelObject> levelObjects(World& world) {
    std::vector<LevelObject> objects;
    world.each<Transform>([&](Entity e, Transform&) {
        if (world.has<TerrainTreeMember>(e)) {
            return;
        }
        const auto* name = world.tryGet<ObjectName>(e);
        objects.push_back(
            {e, name ? name->value : "Object " + std::to_string(e.index), world.has<Collider>(e)});
    });
    std::sort(objects.begin(), objects.end(), [](const LevelObject& a, const LevelObject& b) {
        return a.entity.index < b.entity.index;
    });
    return objects;
}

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
        data_ = std::make_unique<World>();
        entity_ = copyLevelHierarchy(world, source, *data_);
        // Copy suffix is applied when pasting, not while storing the clipboard.
        if (auto* name = world.tryGet<ObjectName>(source)) {
            data_->add(entity_, *name);
        }
    }
    Entity paste(World& world) {
        return data_ ? copyLevelHierarchy(*data_, entity_, world) : Entity{};
    }

  private:
    std::unique_ptr<World> data_;
    Entity entity_;
};
inline void deleteLevelObject(World& world, Entity object) {
    destroyHierarchy(world, object);
}

// Duplicate the selected forest as one transaction; remap links across selected roots.
inline Entity duplicateHierarchySelection(World& world, Entity primary) {
    syncHierarchySelection(world, primary);
    const auto roots = hierarchyBatch(world, primary);
    if (roots.empty()) {
        return {};
    }
    std::vector<Entity> originals, copies;
    for (auto root : roots) {
        for (auto entity : hierarchySubtree(world, root)) {
            originals.push_back(entity);
        }
    }
    auto before = world.snapshot();
    try {
        for (auto entity : originals) {
            copies.push_back(copyLevelObject(world, entity, world));
        }
        auto remap = [&](Entity entity) {
            auto it = std::find(originals.begin(), originals.end(), entity);
            return it == originals.end() ? entity : copies[std::size_t(it - originals.begin())];
        };
        for (std::size_t i = 0; i < originals.size(); ++i) {
            const auto source = originals[i], copy = copies[i];
            if (std::find(roots.begin(), roots.end(), source) == roots.end()) {
                if (const auto* name = world.tryGet<ObjectName>(source)) {
                    world.add(copy, *name);
                }
            }
            const auto parent = getParent(world, source);
            if (parent != Entity{}) {
                setParent(world, copy, remap(parent));
            }
            if (auto* script = world.tryGet<LuauScript>(copy)) {
                for (auto* attachment : scriptSlots(*script)) {
                    for (auto& [name, field] : attachment->fields) {
                        if (auto* ref = std::get_if<ScriptReference>(&field)) {
                            ref->entity = remap(ref->entity);
                        }
                    }
                }
            }
            if (auto* camera = world.tryGet<Camera>(copy)) {
                camera->targetEntity = remap(camera->targetEntity);
            }
            if (auto* tps = world.tryGet<TPSCamera>(copy)) {
                tps->target = remap(tps->target);
                tps->initialized = false;
                tps->resolvedDistance = 0;
            }
            if (auto* bone = world.tryGet<BoneAttachment>(copy)) {
                bone->source = remap(bone->source);
            }
        }
        hierarchySelection.clear();
        for (auto root : roots) {
            hierarchySelection.push_back(remap(root));
        }
        hierarchyPrimary = std::find(roots.begin(), roots.end(), primary) != roots.end()
                               ? remap(primary)
                               : hierarchySelection.back();
        return hierarchyPrimary;
    } catch (...) {
        world.restore(*before);
        throw;
    }
}
inline void deleteHierarchySelection(World& world, Entity primary) {
    for (auto e : hierarchyBatch(world, primary)) {
        deleteLevelObject(world, e);
    }
    hierarchySelection.clear();
    hierarchyPrimary = {};
}

// Search includes ancestors but never mutates the ECS hierarchy.
inline std::unordered_set<std::uint64_t>
hierarchyMatches(World& world, const std::vector<LevelObject>& objects, std::string query) {
    auto lower = [](std::string text) {
        for (char& c : text) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return text;
    };
    query = lower(query);
    std::unordered_set<std::uint64_t> visible;
    for (const auto& object : objects) {
        if (query.empty() || lower(object.name).find(query) != std::string::npos) {
            Entity e = object.entity;
            for (std::size_t depth = 0; depth <= objects.size() && world.alive(e); ++depth) {
                const auto key = (std::uint64_t(e.generation) << 32) | e.index;
                if (!visible.insert(key).second) {
                    break;
                }
                e = getParent(world, e);
            }
        }
    }
    return visible;
}
inline std::uint64_t hierarchyKey(Entity e) {
    return (std::uint64_t(e.generation) << 32) | e.index;
}
inline void hierarchyIcon(World& world, Entity e, ImVec2 p) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    auto at = [&](float x, float y) { return ImVec2(p.x + x, p.y + y); };
    if (world.has<Camera>(e)) {
        draw->AddRect(at(1, 4), at(10, 12), color, 1);
        draw->AddTriangle(at(10, 6), at(15, 3), at(15, 13), color);
    } else if (world.has<DirectionalLight>(e) || world.has<PointLight>(e) ||
               world.has<SpotLight>(e)) {
        draw->AddCircle(at(8, 8), 3, color, 12);
        for (int i = 0; i < 8; ++i) {
            float a = i * kPi / 4;
            draw->AddLine(at(8 + 5 * std::cos(a), 8 + 5 * std::sin(a)),
                          at(8 + 8 * std::cos(a), 8 + 8 * std::sin(a)),
                          color);
        }
    } else if (world.has<AudioSource>(e)) {
        draw->AddRect(at(1, 6), at(5, 11), color);
        draw->AddTriangle(at(5, 6), at(10, 2), at(10, 15), color);
        draw->AddLine(at(13, 4), at(15, 8), color);
        draw->AddLine(at(15, 8), at(13, 13), color);
    } else if (world.has<MeshRenderer>(e)) {
        draw->AddQuad(at(1, 4), at(8, 1), at(15, 4), at(8, 8), color);
        draw->AddLine(at(1, 4), at(1, 12), color);
        draw->AddLine(at(15, 4), at(15, 12), color);
        draw->AddLine(at(1, 12), at(8, 16), color);
        draw->AddLine(at(15, 12), at(8, 16), color);
        draw->AddLine(at(8, 8), at(8, 16), color);
    } else {
        draw->AddRect(at(2, 2), at(14, 14), color, 2);
        draw->AddLine(at(5, 8), at(11, 8), color);
        draw->AddLine(at(8, 5), at(8, 11), color);
    }
}

// Returns true when selection changes. The caller can end any active gizmo gesture.
inline bool drawLevelObjects(World& world,
                             Entity& selected,
                             bool selectionEnabled,
                             const EditorRect* panel = nullptr,
                             bool* focused = nullptr,
                             int* createRequest = nullptr,
                             const char* levelName = "Untitled",
                             bool* renameLevel = nullptr,
                             Entity* createParent = nullptr,
                             Entity* vehicleWheelsRequest = nullptr) {
    if (focused) {
        *focused = false;
    }
    if (dockedEditor && !panelOpen[0]) {
        return false;
    }
    bool changed = false;
    if (!world.alive(selected) && selected != Entity{}) {
        selected = {};
        changed = true;
    }
    if (panel) {
        placeEditorPanel(*panel);
    } else {
        ImGui::SetNextWindowPos(ImVec2(16, 360), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(250, 240), ImGuiCond_FirstUseEver);
    }
    if (beginEditorPanel(panel ? "Hierarchy" : "Level Objects", panel ? fixedPanelFlags : 0)) {
        if (focused) {
            *focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        }
        static std::unordered_set<std::uint64_t> collapsed, known;
        static unsigned expansionEpoch = ~0u;
        if (expansionEpoch != hierarchyExpansionEpoch) {
            collapsed.clear();
            known.clear();
            expansionEpoch = hierarchyExpansionEpoch;
        }
        static Entity renameTarget;
        static char renameName[256]{};
        static bool renameFocus = false;
        bool renameRequested = false;
        const auto objects = levelObjects(world);
        syncHierarchySelection(world, selected);
        static std::vector<Entity> previousRows;
        std::vector<Entity> drawnRows;
        auto reparentDrop = [&](Entity child, Entity parent) {
            const auto batch = hierarchyBatch(world, child);
            for (auto e : batch) {
                if (!canParent(world, e, parent)) {
                    return;
                }
            }
            for (auto e : batch) {
                setParent(world, e, parent);
            }
            changed = true;
        };
        static ImGuiTextFilter search;
        const auto searchPosition = ImGui::GetCursorScreenPos();
        const float searchWidth = ImGui::GetContentRegionAvail().x;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {26.f, ImGui::GetStyle().FramePadding.y});
        ImGui::SetNextItemWidth(searchWidth);
        if (ImGui::InputTextWithHint(
                "##HierarchySearch", "Search", search.InputBuf, IM_ARRAYSIZE(search.InputBuf))) {
            search.Build();
        }
        ImGui::PopStyleVar();
        const auto afterSearch = ImGui::GetCursorScreenPos();
        if (search.InputBuf[0] != '\0') {
            ImGui::SetCursorScreenPos(
                {searchPosition.x + searchWidth - 25.f, searchPosition.y + 2.f});
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
            if (ImGui::SmallButton("x##ClearSearch")) {
                search.Clear();
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Clear search");
            }
            ImGui::SetCursorScreenPos(afterSearch);
        }
        const auto visible = hierarchyMatches(world, objects, search.InputBuf);

        if (!selectionEnabled) {
            ImGui::TextDisabled("Selection is currently disabled");
        }
        ImGui::BeginDisabled(!selectionEnabled);
        if (!panel && world.alive(selected)) {
            const Entity parent = getParent(world, selected);
            const auto* label = world.tryGet<ObjectName>(parent);
            if (ImGui::BeginCombo("Parent",
                                  parent == Entity{} ? "None"
                                  : label            ? label->value.c_str()
                                                     : "Object")) {
                if (ImGui::Selectable("None", parent == Entity{})) {
                    setParent(world, selected, {});
                }
                for (const auto& object : objects) {
                    if (!canParent(world, selected, object.entity)) {
                        continue;
                    }
                    ImGui::PushID(static_cast<int>(object.entity.index));
                    if (ImGui::Selectable(object.name.c_str(), parent == object.entity)) {
                        setParent(world, selected, object.entity);
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        }
        ImGui::Separator();
        ImGui::BeginChild("Objects", ImVec2(0, 0));
        // Build adjacency once rather than scanning the full scene for every row.
        std::unordered_map<std::uint64_t, std::vector<const LevelObject*>> children;
        std::vector<const LevelObject*> roots;
        for (const auto& object : objects) {
            const auto parent = getParent(world, object.entity);
            if (parent == Entity{} || !world.alive(parent)) {
                roots.push_back(&object);
            } else {
                children[hierarchyKey(parent)].push_back(&object);
            }
        }
        struct FlatRow {
            const LevelObject* object;
            int depth;
        };
        std::vector<FlatRow> flatRows;
        flatRows.reserve(objects.size());
        auto flatten = [&](auto&& self, const LevelObject& object, int depth) -> void {
            const auto key = hierarchyKey(object.entity);
            if (!world.alive(object.entity) || !visible.count(key)) {
                return;
            }
            const auto found = children.find(key);
            if (found != children.end() && known.insert(key).second) {
                collapsed.insert(key);
            }
            flatRows.push_back({&object, depth});
            if (depth < 128 && found != children.end() &&
                (!collapsed.count(key) || search.InputBuf[0])) {
                for (const auto* child : found->second) {
                    self(self, *child, depth + 1);
                }
            }
        };
        static Entity popupRow, dragRow;
        if (!ImGui::IsPopupOpen(nullptr,
                                ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            popupRow = {};
        }
        if (!ImGui::GetDragDropPayload()) {
            dragRow = {};
        }
        const float objectHeight =
            std::max({20.0f, ImGui::GetTextLineHeight() + 4, ImGui::GetFrameHeight()});
        auto row = [&](const LevelObject& object, int depth) -> void {
            if (!world.alive(object.entity) || !visible.count(hierarchyKey(object.entity))) {
                return;
            }
            ImGui::PushID(static_cast<int>(object.entity.index));
            ImGui::PushID(static_cast<int>(object.entity.generation));
            if (depth) {
                ImGui::Indent(static_cast<float>(depth) * 12);
            }
            bool prefab = world.has<PrefabInstance>(object.entity);
            for (Entity ancestor = object.entity; world.alive(ancestor);
                 ancestor = getParent(world, ancestor)) {
                if (world.has<PrefabMember>(object.entity) && world.has<PrefabInstance>(ancestor)) {
                    prefab = true;
                    break;
                }
            }
            const bool inactive = !isActive(world, object.entity);
            if (inactive) {
                ImGui::PushStyleColor(ImGuiCol_Text,
                                      ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            } else if (prefab) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.35f, .65f, 1, 1));
            }
            const auto key = hierarchyKey(object.entity);
            const bool hasChildren = children.count(key) != 0;
            if (hasChildren) {
                // Let the Hierarchy background show through in every button state.
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0, 0, 0, 0));
                if (ImGui::ArrowButton("##Fold",
                                       collapsed.count(key) ? ImGuiDir_Right : ImGuiDir_Down)) {
                    if (!collapsed.erase(key)) {
                        collapsed.insert(key);
                    }
                }
                ImGui::PopStyleColor(3);
                ImGui::SameLine(0, 2);
            } else {
                ImGui::Dummy(ImVec2(ImGui::GetFrameHeight(), 1));
                ImGui::SameLine(0, 2);
            }
            const auto iconPos = ImGui::GetCursorScreenPos();
            // Reserve pixels rather than spaces (font-dependent widths can overlap the icon).
            if (ImGui::Selectable(("##object" + std::to_string(object.entity.index)).c_str(),
                                  std::find(hierarchySelection.begin(),
                                            hierarchySelection.end(),
                                            object.entity) != hierarchySelection.end(),
                                  ImGuiSelectableFlags_AllowDoubleClick,
                                  ImVec2(0, objectHeight))) {
                if (ImGui::GetIO().KeyShift && world.alive(selected)) {
                    auto first = std::find(previousRows.begin(), previousRows.end(), selected),
                         last = std::find(previousRows.begin(), previousRows.end(), object.entity);
                    if (first != previousRows.end() && last != previousRows.end()) {
                        if (first > last) {
                            std::swap(first, last);
                        }
                        hierarchySelection.assign(first, last + 1);
                    }
                } else if (ImGui::GetIO().KeyCtrl) {
                    auto found = std::find(
                        hierarchySelection.begin(), hierarchySelection.end(), object.entity);
                    if (found != hierarchySelection.end()) {
                        hierarchySelection.erase(found);
                    } else {
                        hierarchySelection.push_back(object.entity);
                    }
                } else {
                    hierarchySelection = {object.entity};
                }
                selected = hierarchySelection.empty() ? Entity{} : hierarchySelection.back();
                hierarchyPrimary = selected;
                changed = true;
            }
            if (selectionEnabled && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                renameTarget = object.entity;
                renameRequested = true;
            }
            // Row tint must not leak into the popup's text/menu colors.
            if (prefab || inactive) {
                ImGui::PopStyleColor();
            }
            if (ImGui::BeginPopupContextItem("Object actions")) {
                popupRow = object.entity;
                if (vehicleWheelsRequest && world.has<Vehicle>(object.entity) &&
                    ImGui::MenuItem("Create wheel meshes")) {
                    *vehicleWheelsRequest = object.entity;
                    collapsed.erase(hierarchyKey(object.entity));
                }
                if (selected != object.entity) {
                    if (std::find(hierarchySelection.begin(),
                                  hierarchySelection.end(),
                                  object.entity) == hierarchySelection.end()) {
                        hierarchySelection = {object.entity};
                    }
                    selected = object.entity;
                    hierarchyPrimary = selected;
                    changed = true;
                }
                if (createRequest && ImGui::BeginMenu("Create child")) {
                    int item = drawCreateItems();
                    if (item >= 0) {
                        *createRequest = item;
                        collapsed.erase(hierarchyKey(object.entity));
                        if (createParent) {
                            *createParent = object.entity;
                        }
                    }
                    ImGui::EndMenu();
                }
                ImGui::TextUnformatted(object.name.c_str());
                ImGui::Separator();
                if (ImGui::MenuItem("Rename...", "F2")) {
                    renameTarget = object.entity;
                    renameRequested = true;
                }
                if (ImGui::MenuItem("Duplicate")) {
                    selected = duplicateHierarchySelection(world, object.entity);
                    changed = true;
                }
                if (ImGui::MenuItem(
                        "Unparent", nullptr, false, getParent(world, object.entity) != Entity{})) {
                    for (auto e : hierarchyBatch(world, object.entity)) {
                        setParent(world, e, {});
                    }
                    changed = true;
                }
                if (ImGui::MenuItem("Delete")) {
                    deleteHierarchySelection(world, object.entity);
                    selected = {};
                    changed = true;
                }
                ImGui::EndPopup();
            }
            if (ImGui::BeginDragDropSource()) {
                dragRow = object.entity;
                ImGui::SetDragDropPayload("LEVEL_OBJECT", &object.entity, sizeof(Entity));
                ImGui::TextUnformatted(object.name.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget()) {

                if (const auto* payload = ImGui::AcceptDragDropPayload("LEVEL_OBJECT")) {
                    const Entity child = *static_cast<const Entity*>(payload->Data);
                    reparentDrop(child, object.entity);
                }
                ImGui::EndDragDropTarget();
            }
            if (inactive) {
                ImGui::PushStyleColor(ImGuiCol_Text,
                                      ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            } else if (prefab) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.35f, .65f, 1, 1));
            }
            hierarchyIcon(world, object.entity, ImVec2(iconPos.x, iconPos.y + 2));
            ImGui::GetWindowDrawList()->AddText(ImVec2(iconPos.x + 24, iconPos.y + 2),
                                                ImGui::GetColorU32(ImGuiCol_Text),
                                                object.name.c_str());
            if (depth) {
                ImGui::Unindent(static_cast<float>(depth) * 12);
            }
            if (prefab || inactive) {
                ImGui::PopStyleColor();
            }
            ImGui::PopID();
            ImGui::PopID();
        };
        // Level root is not an entity; dropping here unparents selected roots.
        ImGui::SetNextItemOpen(true, search.InputBuf[0] ? ImGuiCond_Always : ImGuiCond_Once);
        const auto rootPosition = ImGui::GetCursorScreenPos();
        const bool rootOpen = ImGui::TreeNodeEx(
            "##LevelRoot", ImGuiTreeNodeFlags_SpanAvailWidth, "    %s", levelName);
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* payload = ImGui::AcceptDragDropPayload("LEVEL_OBJECT")) {
                reparentDrop(*static_cast<const Entity*>(payload->Data), {});
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopupContextItem("Level root")) {
            if (ImGui::MenuItem("Rename Level...", nullptr, false, renameLevel != nullptr) &&
                renameLevel) {
                *renameLevel = true;
            }
            ImGui::EndPopup();
        }
        auto* rootDraw = ImGui::GetWindowDrawList();
        rootDraw->AddQuad(ImVec2(rootPosition.x + 22, rootPosition.y + 3),
                          ImVec2(rootPosition.x + 28, rootPosition.y),
                          ImVec2(rootPosition.x + 34, rootPosition.y + 3),
                          ImVec2(rootPosition.x + 28, rootPosition.y + 7),
                          ImGui::GetColorU32(ImGuiCol_Text));
        rootDraw->AddLine(ImVec2(rootPosition.x + 22, rootPosition.y + 7),
                          ImVec2(rootPosition.x + 28, rootPosition.y + 11),
                          ImGui::GetColorU32(ImGuiCol_Text));
        rootDraw->AddLine(ImVec2(rootPosition.x + 28, rootPosition.y + 11),
                          ImVec2(rootPosition.x + 34, rootPosition.y + 7),
                          ImGui::GetColorU32(ImGuiCol_Text));
        if (rootOpen) {
            ImGui::Indent(8);
            for (const auto* object : roots) {
                flatten(flatten, *object, 0);
            }
            for (const auto& item : flatRows) {
                drawnRows.push_back(item.object->entity);
            }
            // Clipping skips widget/icon/text submission, but logical row order
            // remains complete for Shift selection across offscreen objects.
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(flatRows.size()),
                          objectHeight + ImGui::GetStyle().ItemSpacing.y);
            for (int i = 0; i < static_cast<int>(flatRows.size()); ++i) {
                if (flatRows[i].object->entity == popupRow ||
                    flatRows[i].object->entity == dragRow) {
                    clipper.IncludeItemByIndex(i);
                }
            }
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    row(*flatRows[i].object, flatRows[i].depth);
                }
            }
            if (visible.empty() && search.InputBuf[0]) {
                ImGui::TextDisabled("No matching objects");
            }
            ImGui::Unindent(8);
            ImGui::TreePop();
        }
        previousRows = drawnRows;
        ImGui::InvisibleButton("##HierarchyBackground",
                               ImVec2(std::max(1.f, ImGui::GetContentRegionAvail().x),
                                      std::max(32.f, ImGui::GetContentRegionAvail().y)));
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* payload = ImGui::AcceptDragDropPayload("LEVEL_OBJECT")) {
                reparentDrop(*static_cast<const Entity*>(payload->Data), {});
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            changed = selected != Entity{};
            selected = {};
            hierarchyPrimary = {};
            hierarchySelection.clear();
        }
        if (createRequest && ImGui::BeginPopupContextItem("Hierarchy empty actions")) {
            if (ImGui::BeginMenu("Create")) {
                int item = drawCreateItems();
                if (item >= 0) {
                    *createRequest = item;
                }
                ImGui::EndMenu();
            }
            ImGui::EndPopup();
        }
        if (selectionEnabled && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
            !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && world.alive(selected) &&
            ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
            renameTarget = selected;
            renameRequested = true;
        }
        if (renameRequested && world.alive(renameTarget)) {
            const auto* name = world.tryGet<ObjectName>(renameTarget);
            std::snprintf(
                renameName, sizeof(renameName), "%s", name ? name->value.c_str() : "Object");
            ImGui::SetNextWindowPos(ImGui::GetMousePos(), ImGuiCond_Appearing);
            ImGui::OpenPopup("Rename GameObject");
            renameFocus = true;
        }
        if (ImGui::BeginPopup("Rename GameObject", ImGuiWindowFlags_AlwaysAutoResize)) {
            if (renameFocus) {
                ImGui::SetKeyboardFocusHere();
                renameFocus = false;
            }
            ImGui::SetNextItemWidth(220);
            const bool enter = ImGui::InputText("##Name",
                                                renameName,
                                                sizeof(renameName),
                                                ImGuiInputTextFlags_EnterReturnsTrue |
                                                    ImGuiInputTextFlags_AutoSelectAll);
            if (enter || ImGui::Button("Rename")) {
                if (world.alive(renameTarget) &&
                    std::string(renameName).find_first_not_of(" \t\r\n") != std::string::npos) {
                    world.add(renameTarget, ObjectName{renameName});
                    changed = true;
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsAnyItemHovered()) {
            changed = selected != Entity{};
            selected = {};
        }
        ImGui::EndChild();
        ImGui::EndDisabled();
    }
    ImGui::End();
    return changed;
}
