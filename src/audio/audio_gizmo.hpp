#pragma once
#include "audio/audio_source.hpp"
#include "rendering/mesh.hpp"
#include <cmath>

// Selected hearing-range colour matches the Windows 7/Aero speaker artwork.
inline constexpr Vec3 audioSourceGizmoColor{1.f, .65f, .04f};

// Distance is a world-space hearing range, not scaled by the owner's Transform.
inline MeshData audioSourceRange(const AudioSource& source) {
    MeshData mesh;
    mesh.topology = MeshData::Topology::Lines;
    if (!std::isfinite(source.distance) || source.distance <= 0) {
        return mesh;
    }
    const float radius = std::min(source.distance, 10000.0f);
    constexpr int segments = 24;
    for (int axis = 0; axis < 3; ++axis) {
        for (int i = 0; i < segments; ++i) {
            auto point = [&](int j) {
                float a = 2 * kPi * j / segments;
                float u = radius * std::cos(a), v = radius * std::sin(a);
                return axis == 0 ? Vec3{0, u, v} : axis == 1 ? Vec3{u, 0, v} : Vec3{u, v, 0};
            };
            mesh.vertices.push_back({point(i), {}});
            mesh.vertices.push_back({point(i + 1), {}});
        }
    }
    return mesh;
}
