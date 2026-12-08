#pragma once
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/scene_picking.hpp"
#include "scene/camera.hpp"
#include <imgui.h>

inline bool drawLightHandles(World& world,
                             Entity selected,
                             const AssetManager& assets,
                             const OrbitCamera& camera,
                             const EditorRect& rect,
                             EditorHistory& history,
                             bool enabled) {
    static Entity owner{};
    static int active = -1;
    static Vec3 dragOrigin{}, dragAxis{};
    static float dragFactor = 1;
    if (owner != selected || !enabled || !world.has<Transform>(selected)) {
        if (active >= 0 && world.alive(owner)) {
            history.commit(world, owner);
        }
        active = -1;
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
    const auto up = rotateVector(pose.rotation, {0, 1, 0});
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
    auto line = [&](Vec3 a, Vec3 b) {
        ImVec2 p, q;
        if (screen(a, p) && screen(b, q)) {
            draw->AddLine(p, q, IM_COL32(255, 209, 80, 180), 1.5f);
        }
    };
    auto ring = [&](Vec3 center, Vec3 x, Vec3 y, float radius) {
        for (int k = 0; k < 64; ++k) {
            const float a = 2 * kPi * k / 64, b = 2 * kPi * (k + 1) / 64;
            line(center + (x * std::cos(a) + y * std::sin(a)) * radius,
                 center + (x * std::cos(b) + y * std::sin(b)) * radius);
        }
    };
    const float tangent = std::tan(radians(light->outerAngle));
    if (point) {
        ring(pose.position, right, up, light->range);
        ring(pose.position, right, forward, light->range);
        ring(pose.position, up, forward, light->range);
    }
    if (spot) {
        const auto center = pose.position + forward * light->range;
        const float radius = tangent * light->range;
        ring(center, right, up, radius);
        for (auto axis : {right, up, right * -1.f, up * -1.f}) {
            line(pose.position, center + axis * radius);
        }
    }
    if (sun) {
        line(pose.position, pose.position + forward * 2);
    }
    const auto mouse = ImGui::GetIO().MousePos;
    const auto ray = camera.rayThrough((mouse.x - rect.x) / rect.width,
                                       (mouse.y - rect.y) / rect.height,
                                       rect.width / rect.height);
    bool hovered = false;
    for (int i = 0; i < (sun ? 1 : spot ? 2 : 6); ++i) {
        Vec3 axis = right, origin = pose.position;
        float factor = 1, value = light->range;
        if (sun) {
            axis = forward;
            value = 2;
        } else if (spot) {
            if (i == 0) {
                axis = forward + up * tangent;
                factor = std::sqrt(dot(axis, axis));
                axis = axis * (1 / factor);
                value *= factor;
            } else {
                origin = origin + forward * light->range;
                value = tangent * light->range;
            }
        } else {
            const Vec3 axes[]{right, up, forward, right * -1.f, up * -1.f, forward * -1.f};
            axis = axes[i];
        }
        ImVec2 p;
        if (!screen(origin + axis * value, p)) {
            continue;
        }
        const bool over = rect.contains(mouse.x, mouse.y) && std::abs(mouse.x - p.x) < 9 &&
                          std::abs(mouse.y - p.y) < 9;
        hovered |= over;
        draw->AddCircleFilled(p, over || active == i ? 6 : 4, IM_COL32(255, 209, 80, 255));
        if (over) {
            ImGui::SetTooltip("%s",
                              sun              ? "Drag to aim at world geometry"
                              : spot && i == 1 ? "Drag cone radius"
                                               : "Drag light range");
        }
        if (over && ImGui::IsMouseClicked(0) && active < 0) {
            history.commit(world, selected);
            active = i;
            dragOrigin = origin;
            dragAxis = axis;
            dragFactor = factor;
        }
    }
    if (active >= 0 && ImGui::IsMouseDown(0)) {
        if (sun) {
            if (rect.contains(mouse.x, mouse.y)) {
                float distance = 10000;
                if (ScenePicking::pick(world, assets, ray, distance) != Entity{}) {
                    const auto delta = ray.origin + ray.direction * distance - pose.position;
                    if (dot(delta, delta) > 1e-8f) {
                        const auto d = normalize(delta);
                        pose.rotation =
                            rotationFromEuler({std::asin(std::clamp(d.y, -1.f, 1.f)) * 180 / kPi,
                                               std::atan2(-d.x, -d.z) * 180 / kPi,
                                               0});
                    }
                }
            }
        } else {
            const auto delta = dragOrigin - ray.origin;
            const float parallel = dot(dragAxis, ray.direction), denom = 1 - parallel * parallel;
            if (denom > 1e-5f) {
                const float parameter =
                    (parallel * dot(delta, ray.direction) - dot(delta, dragAxis)) / denom;
                if (spot && active == 1) {
                    light->outerAngle =
                        std::clamp(std::atan2(std::max(0.f, parameter), light->range) * 180 / kPi,
                                   light->innerAngle + .01f,
                                   85.f);
                } else {
                    light->range = std::clamp(parameter / dragFactor, .1f, 10000.f);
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
