#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "scene/camera.hpp"
#include "terrain/terrain_tools.hpp"
#include <imgui.h>

// Terrain storage is square: edge handles resize both horizontal axes, preserving
// texture density and the opposite corner. No height samples are discarded.
inline bool drawTerrainEdges(World& world,
                             Entity selected,
                             const OrbitCamera& camera,
                             const EditorRect& rect,
                             EditorHistory& history,
                             bool enabled) {
    static Entity owner{};
    static int active = -1;
    static Vec3 origin{}, axis{};
    static Transform initial{};
    static float initialSize = 0, axisScale = 1;
    auto* terrain = world.tryGet<Terrain>(selected);
    auto* pose = world.tryGet<Transform>(selected);
    if (owner != selected || !enabled || !terrain || !terrain->data || !pose) {
        if (active >= 0 && world.alive(owner)) {
            history.commit(world, owner);
        }
        active = -1;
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
    auto point = [&](float x, float z) {
        return pose->position + rotateVector(pose->rotation, Vec3{x, 0, z} * pose->scale);
    };
    const float size = terrain->data->size;
    auto* draw = ImGui::GetWindowDrawList();
    const Vec3 corners[]{point(0, 0), point(size, 0), point(size, size), point(0, size)};
    bool hovered = false;
    for (int i = 0; i < 4; ++i) {
        ImVec2 a, b;
        if (screen(corners[i], a) && screen(corners[(i + 1) % 4], b)) {
            draw->AddLine(a, b, IM_COL32(70, 215, 255, 200), 2);
        }
        const auto midpoint = (corners[i] + corners[(i + 1) % 4]) * .5f;
        if (!screen(midpoint, a)) {
            continue;
        }
        const bool over = rect.contains(mouse.x, mouse.y) && std::abs(mouse.x - a.x) < 9 &&
                          std::abs(mouse.y - a.y) < 9;
        hovered |= over;
        draw->AddCircleFilled(a, over || active == i ? 6 : 4, IM_COL32(70, 215, 255, 255));
        if (over) {
            ImGui::SetTooltip("Drag to resize square terrain (opposite corner stays fixed)");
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
            initial = *pose;
            initialSize = size;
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
            const float next = std::clamp(initialSize + movement, 1.f, 10000.f);
            if (std::abs(next - terrain->data->size) > .001f) {
                Terrains::resize(*terrain, next);
                pose->position = initial.position;
                if (active == 0 || active == 3) {
                    const float offset = initialSize - next;
                    pose->position =
                        initial.position +
                        rotateVector(initial.rotation, Vec3{offset, 0, offset} * initial.scale);
                }
            }
        }
    }
    const bool captured = hovered || active >= 0;
    if (active >= 0 && !ImGui::IsMouseDown(0)) {
        history.commit(world, selected);
        active = -1;
    }
    return captured;
}
