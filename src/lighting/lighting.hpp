#pragma once
#include "core/components.hpp"
#include "core/frustum.hpp"
#include "lighting/baked_source.hpp"
#include <algorithm>
#include <vector>

namespace Lighting {
constexpr int maxLights = 16, maxShadowLayers = 12, shadowResolution = 1024;
struct Light {
    Entity entity;
    LightSettings settings;
    Vec3 position, direction;
    int type = 0, shadowLayer = -1; // directional=0, point=1, spot=2
    float priority = 0;
    int shadowCount = 1;
    int dynamicShadowLayer = -1;
    Vec3 right{1, 0, 0}, up{0, 1, 0};
};
// Conservative sphere/frustum test. The same test culls lights and shadow casters.
inline bool visibleSphere(const Mat4& vp, Vec3 center, float radius) {
    for (int axis = 0; axis < 3; ++axis) {
        for (int sign : {-1, 1}) {
            const float a = vp.m[3] + sign * vp.m[axis], b = vp.m[7] + sign * vp.m[4 + axis],
                        c = vp.m[11] + sign * vp.m[8 + axis], d = vp.m[15] + sign * vp.m[12 + axis];
            if (a * center.x + b * center.y + c * center.z + d <
                -radius * std::sqrt(a * a + b * b + c * c)) {
                return false;
            }
        }
    }
    return true;
}
using Frustum = ViewFrustum; // Compatibility for existing lighting clients.
// Caller-owned scratch storage avoids allocation churn across viewport renders.
inline void gather(World& world,
                   const Mat4& vp,
                   Vec3 eye,
                   std::vector<Light>& lights,
                   bool cascaded = false,
                   const AssetManager* assets = nullptr) {
    lights.clear();
    static thread_local BakedSourceCache bakedSources;
    const Frustum frustum(vp);
    auto collect = [&](int type, Entity e, const LightSettings& l, const Transform& t) {
        if (!isActive(world, e) || !l.enabled || l.intensity <= 0 || !validLight(l) ||
            !std::isfinite(t.position.x) || !std::isfinite(t.position.y) ||
            !std::isfinite(t.position.z)) {
            return;
        }
        // Accepted static point/spot bakes already contain direct illumination.
        // Exclude the source itself, including specular, shadow allocation and
        // dynamic-receiver lighting; per-receiver masks alone are mixed lighting.
        if (type != 0 && assets && bakedSources.accepted(*assets, l)) {
            return;
        }
        if (type != 0 && !frustum.visible(t.position, l.range)) {
            return;
        }
        auto r = rotationMatrix(normalize(t.rotation));
        Light light{e, l, t.position, normalize(Vec3{-r.m[6], -r.m[7], -r.m[8]}), type};
        light.right = {r.m[0], r.m[1], r.m[2]};
        light.up = {r.m[3], r.m[4], r.m[5]};
        const auto delta = t.position - eye;
        const float distance = std::max(0.f, std::sqrt(dot(delta, delta)) - l.range);
        if (type != 0 && l.lodEnabled) {
            if (distance >= l.lodDistance) {
                return;
            }
            const float fade =
                std::clamp((l.lodDistance - distance) / (.2f * l.lodDistance), 0.f, 1.f);
            light.settings.intensity *= fade * fade * (3 - 2 * fade);
            if (distance >= l.lodShadowDistance) {
                light.settings.shadows = false;
                light.settings.shadowQuality = 0;
            } else {
                const int reduction = distance >= l.lodShadowDistance * .75f  ? 2
                                      : distance >= l.lodShadowDistance * .5f ? 1
                                                                              : 0;
                if (l.shadowQuality > 0) {
                    light.settings.shadowQuality = std::max(1, l.shadowQuality - reduction);
                }
            }
        }
        light.priority = type == 0 ? -1.0f : dot(delta, delta) / std::max(.01f, l.range * l.range);
        lights.push_back(light);
    };
    world.eachReadOnly<DirectionalLight, Transform>(
        [&](Entity e, const DirectionalLight& l, const Transform& t) { collect(0, e, l, t); });
    world.eachReadOnly<PointLight, Transform>(
        [&](Entity e, const PointLight& l, const Transform& t) { collect(1, e, l, t); });
    world.eachReadOnly<SpotLight, Transform>(
        [&](Entity e, const SpotLight& l, const Transform& t) { collect(2, e, l, t); });
    auto priority = [](const Light& a, const Light& b) {
        if (a.priority != b.priority) {
            return a.priority < b.priority;
        }
        if (a.entity.index != b.entity.index) {
            return a.entity.index < b.entity.index;
        }
        return a.type < b.type;
    };
    if (lights.size() > maxLights) {
        std::partial_sort(lights.begin(), lights.begin() + maxLights, lights.end(), priority);
        lights.resize(maxLights);
    } else {
        std::sort(lights.begin(), lights.end(), priority);
    }
    int layers = 0;
    for (auto& l : lights) {
        const int count = l.type == 1 ? 6 : (l.type == 0 && cascaded ? 4 : 1);
        l.shadowCount = count;
        if (l.settings.shadows && l.settings.shadowQuality > 0 &&
            layers + count <= maxShadowLayers) {
            l.shadowLayer = layers;
            layers += count;
        }
    }
}
inline std::vector<Light> gather(World& world, const Mat4& vp, Vec3 eye) {
    std::vector<Light> lights;
    gather(world, vp, eye, lights);
    return lights;
}
inline Mat4 shadowMatrix(const Light& light, Vec3 eye, int face = 0, int resolution = 0) {
    const auto& l = light.settings;
    Vec3 direction = light.direction, up{0, 1, 0};
    if (light.type == 1) {
        const Vec3 directions[]{
            {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        const Vec3 ups[]{{0, -1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, -1, 0}};
        direction = directions[face];
        up = ups[face];
    } else if (std::abs(dot(direction, up)) > .98f) {
        up = {0, 0, 1};
    }
    if (light.type == 0) {
        const float extent = l.shadowDistance;
        // Snap the view anchor in light space to shadow texels to reduce shimmer.
        const Vec3 right = normalize(cross(direction, up)), vertical = cross(right, direction);
        const float texel = 2 * extent / (resolution > 0 ? resolution : lightShadowResolution(l));
        eye = eye + right * (std::floor(dot(eye, right) / texel) * texel - dot(eye, right)) +
              vertical * (std::floor(dot(eye, vertical) / texel) * texel - dot(eye, vertical));
        Mat4 projection{};
        projection.m[0] = projection.m[5] = 1 / extent;
        projection.m[10] = -1 / (2 * extent);
        projection.m[14] = -1;
        projection.m[15] = 1;
        return multiply(projection, lookAt(eye - direction * (2 * extent), eye, up));
    }
    return multiply(
        perspective((light.type == 1 ? 90.0f : 2 * l.outerAngle) * kPi / 180, 1, .05f, l.range),
        lookAt(light.position, light.position + direction, up));
}
} // namespace Lighting
