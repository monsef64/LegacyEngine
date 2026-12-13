#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "scene/camera.hpp"
#include "terrain/terrain_placement.hpp"
#include <imgui.h>
#include <array>

// Click a perimeter marker to add a standard flat neighbor: corners add
// diagonally and edge centers add toward the marked side.
inline bool drawTerrainTileHandles(World& world,
                               Entity& selected,
                               const OrbitCamera& camera,
                               const EditorRect& rect,
                               EditorHistory& history,
                               bool enabled) {
    auto* terrain = world.tryGet<Terrain>(selected);
    auto* pose = world.tryGet<Transform>(selected);
    if (!enabled || !terrain || !terrain->data || !pose || rect.width <= 0 || rect.height <= 0) {
        return false;
    }

    const auto& data = *terrain->data;
    if (data.resolution < 2 ||
        data.heights.size() != std::size_t(data.resolution) * std::size_t(data.resolution)) {
        return false;
    }
    const int last = data.resolution - 1, middle = last / 2;
    const auto vp = camera.viewProjection(rect.width / rect.height);
    const auto mouse = ImGui::GetIO().MousePos;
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
    auto worldPoint = [&](int x, int z) {
        const auto local = Terrains::point(data, x, z);
        return pose->position + rotateVector(pose->rotation, local * pose->scale);
    };

    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({rect.x, rect.y}, {rect.x + rect.width, rect.y + rect.height}, true);
    for (int side = 0; side < 4; ++side) {
        ImVec2 previous{}, current{};
        bool previousVisible = false;
        for (int i = 0; i <= last; ++i) {
            const int x = side == 1 ? last : side == 3 ? 0 : side == 0 ? i : last - i;
            const int z = side == 0 ? 0 : side == 2 ? last : side == 1 ? i : last - i;
            const bool visible = screen(worldPoint(x, z), current);
            if (i > 0 && previousVisible && visible) {
                draw->AddLine(previous, current, IM_COL32(70, 215, 255, 190), 2);
            }
            previous = current;
            previousVisible = visible;
        }
    }

    struct Handle {
        int x, z;
        Terrains::TileHandle placement;
        const char* label;
        bool corner;
    };
    const Handle handles[]{{0, 0, Terrains::TileHandle::TopLeft, "top-left corner", true},
                            {last, 0, Terrains::TileHandle::TopRight, "top-right corner", true},
                            {last,
                             last,
                             Terrains::TileHandle::BottomRight,
                             "bottom-right corner",
                             true},
                            {0, last, Terrains::TileHandle::BottomLeft, "bottom-left corner", true},
                            {middle, 0, Terrains::TileHandle::Top, "top-side center", false},
                            {last, middle, Terrains::TileHandle::Right, "right-side center", false},
                            {middle, last, Terrains::TileHandle::Bottom, "bottom-side center", false},
                            {0, middle, Terrains::TileHandle::Left, "left-side center", false}};
    constexpr std::size_t handleCount = sizeof(handles) / sizeof(handles[0]);
    std::array<ImVec2, handleCount> handlePoints{};
    std::array<bool, handleCount> handleVisible{};
    int hovered = -1;
    float closest = 100.f;
    for (std::size_t i = 0; i < handleCount; ++i) {
        if (!screen(worldPoint(handles[i].x, handles[i].z), handlePoints[i])) {
            continue;
        }
        handleVisible[i] = true;
        const float dx = mouse.x - handlePoints[i].x, dy = mouse.y - handlePoints[i].y;
        const float distanceSquared = dx * dx + dy * dy;
        if (rect.contains(mouse.x, mouse.y) && distanceSquared <= closest) {
            closest = distanceSquared;
            hovered = int(i);
        }
    }
    for (std::size_t i = 0; i < handleCount; ++i) {
        if (!handleVisible[i]) {
            continue;
        }
        const bool over = int(i) == hovered;
        const auto& handle = handles[i];
        const ImU32 color = over ? IM_COL32(255, 225, 125, 255)
                                 : handle.corner ? IM_COL32(70, 215, 255, 255)
                                                 : IM_COL32(255, 180, 70, 255);
        draw->AddCircleFilled(
            handlePoints[i], over ? 7.f : handle.corner ? 5.f : 6.f, color);
    }
    const bool captured = hovered >= 0;
    if (captured) {
        const auto& handle = handles[hovered];
        ImGui::SetTooltip(handle.corner
                              ? "Click to add a flat 128 x 128 terrain tile diagonally out from the %s"
                              : "Click to add a flat 128 x 128 terrain tile beside the %s",
                          handle.label);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            try {
                history.commit(world, selected);
                const Entity added = Terrains::addAdjacentTile(world, selected, handle.placement);
                if (world.alive(added)) {
                    selected = added;
                    syncHierarchySelection(world, selected);
                    history.commit(world, selected);
                }
            } catch (const std::exception& error) {
                ImGui::SetTooltip("Cannot add terrain tile: %s", error.what());
            }
        }
    }
    draw->PopClipRect();
    return captured;
}
