#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "scene/camera.hpp"
#include "terrain/terrain_tools.hpp"
#include <imgui.h>

// Each corner can be dragged independently. Its displacement is interpolated
// along the two adjacent boundaries; the other three corners remain fixed.
inline bool drawTerrainCorners(World& world,
                               Entity selected,
                               const OrbitCamera& camera,
                               const EditorRect& rect,
                               EditorHistory& history,
                               bool enabled) {
    static Entity owner{};
    static int active = -1;
    static Vec3 planeOrigin{}, planeNormal{0, 1, 0}, initialPointerLocal{};
    static Terrains::CornerOffset initialCorner{};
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
    if (!enabled || !terrain || !terrain->data || !pose || rect.width <= 0 || rect.height <= 0 ||
        std::abs(pose->scale.x * pose->scale.y * pose->scale.z) < 1e-8f) {
        return false;
    }

    const auto vp = camera.viewProjection(rect.width / rect.height);
    const auto mouse = ImGui::GetIO().MousePos;
    const auto ray = camera.rayThrough((mouse.x - rect.x) / rect.width,
                                       (mouse.y - rect.y) / rect.height,
                                       rect.width / rect.height);
    auto screen = [&](Vec3 p, ImVec2& out) {
        const float w = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
        if (w <= .001f) {
            return false;
        }
        out = {rect.x + ((vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12]) / w + 1) *
                            rect.width * .5f,
               rect.y + (1 - (vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13]) / w) *
                            rect.height * .5f};
        return true;
    };
    auto localPoint = [&](Vec3 p) {
        const Quat inverse{-pose->rotation.x, -pose->rotation.y, -pose->rotation.z, pose->rotation.w};
        const auto local = rotateVector(inverse, p - pose->position);
        return Vec3{local.x / pose->scale.x, local.y / pose->scale.y, local.z / pose->scale.z};
    };
    auto intersectPlane = [&](Vec3 point, Vec3 normal, Vec3& result) {
        const float denominator = dot(ray.direction, normal);
        if (std::abs(denominator) < 1e-7f) {
            return false;
        }
        const float distance = dot(point - ray.origin, normal) / denominator;
        if (!std::isfinite(distance) || distance < 0) {
            return false;
        }
        result = ray.origin + ray.direction * distance;
        return std::isfinite(result.x) && std::isfinite(result.y) && std::isfinite(result.z);
    };

    const auto& data = *terrain->data;
    const int last = data.resolution - 1;
    auto edgePoint = [&](int side, int index) {
        const int x = side == 1 ? last : side == 3 ? 0 : side == 0 ? index : last - index;
        const int z = side == 0 ? 0 : side == 2 ? last : side == 1 ? index : last - index;
        return pose->position + rotateVector(pose->rotation, Terrains::point(data, x, z) * pose->scale);
    };
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({rect.x, rect.y}, {rect.x + rect.width, rect.y + rect.height}, true);
    bool hovered = false;
    for (int side = 0; side < 4; ++side) {
        ImVec2 previous{}, current{};
        bool previousVisible = false;
        for (int i = 0; i <= last; ++i) {
            const auto worldPoint = edgePoint(side, i);
            const bool visible = screen(worldPoint, current);
            if (i > 0 && previousVisible && visible) {
                draw->AddLine(previous, current, IM_COL32(70, 215, 255, 200), 2);
            }
            previous = current;
            previousVisible = visible;
        }
    }

    static constexpr const char* names[]{"Top-left", "Top-right", "Bottom-right", "Bottom-left"};
    bool captured = false;
    for (int corner = 0; corner < 4; ++corner) {
        const int x = corner == 0 || corner == 3 ? 0 : last;
        const int z = corner == 0 || corner == 1 ? 0 : last;
        const Vec3 local = Terrains::point(data, x, z);
        const Vec3 worldPoint = pose->position + rotateVector(pose->rotation, local * pose->scale);
        ImVec2 screenPoint;
        if (!screen(worldPoint, screenPoint)) {
            continue;
        }
        const bool over = rect.contains(mouse.x, mouse.y) &&
                          std::abs(mouse.x - screenPoint.x) < 10 &&
                          std::abs(mouse.y - screenPoint.y) < 10;
        hovered |= over;
        draw->AddCircleFilled(screenPoint,
                              over || active == corner ? 7.f : 5.f,
                              IM_COL32(70, 215, 255, 255));
        if (over) {
            ImGui::SetTooltip("Drag the %s corner; adjacent boundaries interpolate, the other corners stay fixed, and folded cells are prevented",
                              names[corner]);
        }
        if (over && ImGui::IsMouseClicked(0) && active < 0) {
            const Vec3 normal = rotateVector(pose->rotation, Vec3{0, 1, 0});
            Vec3 pointer;
            if (!intersectPlane(worldPoint, normal, pointer)) {
                continue;
            }
            history.commit(world, selected);
            active = corner;
            initialData = terrain->data;
            initialCorner = data.corners[corner];
            initialPointerLocal = localPoint(pointer);
            planeOrigin = worldPoint;
            planeNormal = normal;
        }
    }

    if (active >= 0 && ImGui::IsMouseDown(0)) {
        Vec3 pointer;
        if (intersectPlane(planeOrigin, planeNormal, pointer)) {
            const auto local = localPoint(pointer);
            terrain->data = initialData;
            Terrains::moveCorner(*terrain,
                                 active,
                                 initialCorner.x + local.x - initialPointerLocal.x,
                                 initialCorner.z + local.z - initialPointerLocal.z);
        }
    }
    captured = hovered || active >= 0;
    if (active >= 0 && !ImGui::IsMouseDown(0)) {
        history.commit(world, selected);
        active = -1;
        initialData.reset();
    }
    draw->PopClipRect();
    return captured;
}
