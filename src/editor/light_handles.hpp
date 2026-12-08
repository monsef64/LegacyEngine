#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/scene_picking.hpp"
#include "scene/camera.hpp"
#include <imgui.h>

// World-space light controls. Changes use the same history snapshots as curve edits.
inline bool drawLightHandles(World& world,
                             Entity selected,
                             const AssetManager& assets,
                             const OrbitCamera& camera,
                             const EditorRect& rect,
                             EditorHistory& history,
                             bool enabled) {
    static Entity owner{};
    static int active = -1;
    static bool aiming = false;
    if (owner != selected || !enabled || !world.has<Transform>(selected)) {
        active = -1;
        aiming = false;
        owner = selected;
    }
    if (!enabled || rect.width <= 0 || rect.height <= 0 || !world.has<Transform>(selected)) {
        return false;
    }
    auto* sun = world.tryGet<DirectionalLight>(selected);
    auto* spot = world.tryGet<SpotLight>(selected);
    auto* point = world.tryGet<PointLight>(selected);
    LightSettings* light = sun    ? static_cast<LightSettings*>(sun)
                           : spot ? static_cast<LightSettings*>(spot)
                                  : static_cast<LightSettings*>(point);
    if (!light) {
        return false;
    }
    auto& pose = world.get<Transform>(selected);
    const auto vp = camera.viewProjection(rect.width / rect.height);
    const auto forward = rotateVector(pose.rotation, {0, 0, -1});
    const auto right = rotateVector(pose.rotation, {1, 0, 0});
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
    auto* draw = ImGui::GetWindowDrawList();
    const auto up = rotateVector(pose.rotation, {0, 1, 0});
    auto ring = [&](Vec3 center, Vec3 x, Vec3 y, float radius) {
        for (int k = 0; k < 48; ++k) {
            const float a = 2 * kPi * k / 48, b = 2 * kPi * (k + 1) / 48;
            ImVec2 p, q;
            if (screen(center + (x * std::cos(a) + y * std::sin(a)) * radius, p) &&
                screen(center + (x * std::cos(b) + y * std::sin(b)) * radius, q)) {
                draw->AddLine(p, q, IM_COL32(255, 209, 80, 150), 1);
            }
        }
    };
    const auto mouse = ImGui::GetIO().MousePos;
    auto ray = camera.rayThrough((mouse.x - rect.x) / rect.width,
                                 (mouse.y - rect.y) / rect.height,
                                 rect.width / rect.height);
    if (!sun) {
        ring(pose.position, right, up, light->softness);
        if (spot) {
            ring(pose.position + forward * light->range,
                 right,
                 up,
                 std::tan(radians(light->outerAngle)) * light->range);
        }
    }
    bool hovered = false;
    for (int i = 0; i < (sun ? 1 : spot ? 3 : 1); ++i) {
        Vec3 origin = pose.position, axis = right;
        float value = light->softness;
        if (sun) {
            axis = forward;
            value = 2;
        } else if (i == 1) {
            axis = forward;
            value = light->range;
        } else if (i == 2) {
            origin = origin + forward * light->range;
            value = std::tan(radians(light->outerAngle)) * light->range;
        }
        const auto end = origin + axis * std::max(value, .08f);
        ImVec2 a, b;
        if (!screen(end, b)) {
            continue;
        }
        if (screen(origin, a)) {
            draw->AddLine(a, b, IM_COL32(255, 209, 80, 210), 1.5f);
        }
        bool over = rect.contains(mouse.x, mouse.y) && std::abs(mouse.x - b.x) < 9 &&
                    std::abs(mouse.y - b.y) < 9;
        hovered |= over;
        draw->AddCircleFilled(b, over || active == i ? 6 : 4, IM_COL32(255, 209, 80, 255));
        if (over) {
            ImGui::SetTooltip("%s",
                              sun      ? "Click, then click a world surface to aim"
                              : i == 0 ? "Drag source radius"
                              : i == 1 ? "Drag spot length"
                                       : "Drag spot cone radius");
        }
        if (over && ImGui::IsMouseClicked(0) && !aiming && active < 0) {
            history.commit(world, selected);
            if (sun) {
                aiming = true;
            } else {
                active = i;
            }
        }
        if (active == i && ImGui::IsMouseDown(0)) {
            const auto delta = origin - ray.origin;
            const float parallel = dot(axis, ray.direction), denom = 1 - parallel * parallel;
            if (denom > 1e-5f) {
                float parameter = (parallel * dot(delta, ray.direction) - dot(delta, axis)) / denom;
                if (i == 0) {
                    light->softness = std::clamp(parameter, 0.f, 10.f);
                } else if (i == 1) {
                    light->range = std::clamp(parameter, .1f, 10000.f);
                } else {
                    light->outerAngle =
                        std::clamp(std::atan2(std::max(0.f, parameter), light->range) * 180 / kPi,
                                   light->innerAngle + .01f,
                                   85.f);
                }
            }
        }
    }
    if (aiming) {
        ImVec2 a;
        if (screen(pose.position, a)) {
            draw->AddLine(a, mouse, IM_COL32(255, 209, 80, 255));
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            aiming = false;
        }
        if (!hovered && rect.contains(mouse.x, mouse.y) && ImGui::IsMouseClicked(0)) {
            float distance = 10000;
            if (ScenePicking::pick(world, assets, ray, distance) != Entity{}) {
                const auto d = normalize(ray.origin + ray.direction * distance - pose.position);
                if (dot(d, d) > .5f) {
                    pose.rotation =
                        rotationFromEuler({std::asin(std::clamp(d.y, -1.f, 1.f)) * 180 / kPi,
                                           std::atan2(-d.x, -d.z) * 180 / kPi,
                                           0});
                }
                history.commit(world, selected);
                aiming = false;
            }
        }
    }
    const bool captured = hovered || active >= 0 || aiming;
    if (active >= 0 && !ImGui::IsMouseDown(0)) {
        history.commit(world, selected);
        active = -1;
    }
    return captured;
}
