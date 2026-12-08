#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "scene/camera.hpp"
#include "terrain/terrain_tools.hpp"
#include <imgui.h>

// Each handle moves only its perimeter row; all interior geometry stays fixed.
inline bool drawTerrainEdges(World& world,
                             Entity selected,
                             const OrbitCamera& camera,
                             const EditorRect& rect,
                             EditorHistory& history,
                             bool enabled) {
    static Entity owner{};
    static int active = -1;
    static Vec3 origin{}, axis{};
    static float initialEdge = 0, axisScale = 1;
    static std::shared_ptr<Terrains::Data> initialData;
    auto* terrain = world.tryGet<Terrain>(selected);
    auto* pose = world.tryGet<Transform>(selected);
    if (owner != selected || !enabled || !terrain || !terrain->data || !pose) {
        if (active >= 0 && world.alive(owner)) {
            history.commit(world, owner);
        }
        active = -1;
        initialData.reset();
        owner = selected;
    }
    if (!enabled || !terrain || !terrain->data || !pose || rect.width <= 0 || rect.height <= 0) {
        return false;
    }
    const auto vp = camera.viewProjection(rect.width / rect.height);
    const auto mouse = ImGui::GetIO().MousePos;
    const auto ray = camera.rayThrough((mouse.x - rect.x) / rect.width,
                                       (mouse.y - rect.y) / rect.height,
                                       rect.width / rect.height);
    auto screen = [&](Vec3 p, ImVec2& out) {
        float w = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
        if (w <= .001f) {
            return false;
        }
        out = {rect.x + ((vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12]) / w + 1) *
                            rect.width * .5f,
               rect.y + (1 - (vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13]) / w) *
                            rect.height * .5f};
        return true;
    };
    const auto& data = *terrain->data;
    auto edgePoint = [&](int side, int index) {
        const int last = data.resolution - 1;
        const int x = side == 1 ? last : side == 3 ? 0 : side == 0 ? index : last - index;
        const int z = side == 0 ? 0 : side == 2 ? last : side == 1 ? index : last - index;
        return pose->position +
               rotateVector(pose->rotation, Terrains::point(data, x, z) * pose->scale);
    };
    auto* draw = ImGui::GetWindowDrawList();
    bool hovered = false;
    for (int i = 0; i < 4; ++i) {
        ImVec2 a, b;
        for (int index = 0; index < data.resolution - 1; ++index) {
            if (screen(edgePoint(i, index), a) && screen(edgePoint(i, index + 1), b)) {
                draw->AddLine(a, b, IM_COL32(70, 215, 255, 200), 2);
            }
        }
        const auto midpoint = edgePoint(i, (data.resolution - 1) / 2);
        if (!screen(midpoint, a)) {
            continue;
        }
        const bool over = rect.contains(mouse.x, mouse.y) && std::abs(mouse.x - a.x) < 9 &&
                          std::abs(mouse.y - a.y) < 9;
        hovered |= over;
        draw->AddCircleFilled(a, over || active == i ? 6 : 4, IM_COL32(70, 215, 255, 255));
        if (over) {
            ImGui::SetTooltip("Drag this edge only (interior geometry stays fixed)");
        }
        if (over && ImGui::IsMouseClicked(0) && active < 0) {
            const Vec3 localAxis = i == 0   ? Vec3{0, 0, -1}
                                   : i == 1 ? Vec3{1, 0, 0}
                                   : i == 2 ? Vec3{0, 0, 1}
                                            : Vec3{-1, 0, 0};
            auto direction = rotateVector(pose->rotation, localAxis * pose->scale);
            axisScale = std::sqrt(dot(direction, direction));
            if (axisScale < 1e-6f) {
                continue;
            }
            history.commit(world, selected);
            active = i;
            initialEdge = data.edges[i];
            initialData = terrain->data;
            axis = direction * (1 / axisScale);
            origin = midpoint;
        }
    }
    if (active >= 0 && ImGui::IsMouseDown(0)) {
        const auto delta = origin - ray.origin;
        const float parallel = dot(axis, ray.direction), denom = 1 - parallel * parallel;
        if (denom > 1e-5f) {
            const float movement =
                (parallel * dot(delta, ray.direction) - dot(delta, axis)) / denom / axisScale;
            const float next = std::clamp(initialEdge + movement,
                                          -data.size / (data.resolution - 1) + .001f,
                                          10000.f - data.size);
            if (std::abs(next - terrain->data->edges[active]) > .001f) {
                // Re-evaluate from the drag snapshot so shrinking then expanding
                // does not permanently delete foliage during the same gesture.
                terrain->data = initialData;
                Terrains::moveEdge(*terrain, active, next);
            }
        }
    }
    const bool captured = hovered || active >= 0;
    if (active >= 0 && !ImGui::IsMouseDown(0)) {
        history.commit(world, selected);
        active = -1;
        initialData.reset();
    }
    return captured;
}
