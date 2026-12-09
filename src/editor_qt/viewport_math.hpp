#pragma once
#include "core/math.hpp"
#include <algorithm>

// Pure CPU interaction math, with no Qt/GL/window dependency.
namespace QtViewportMath {
inline Vec3 axis(int index) {
    return index == 0 ? Vec3{1, 0, 0} : index == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
}
inline Vec3 rotate(Quat rotation, Vec3 value) {
    rotation = normalize(rotation);
    const Vec3 vector{rotation.x, rotation.y, rotation.z};
    const auto tangent = cross(vector, value) * 2;
    return value + tangent * rotation.w + cross(vector, tangent);
}
inline Quat inverse(Quat rotation) {
    rotation = normalize(rotation);
    return {-rotation.x, -rotation.y, -rotation.z, rotation.w};
}
inline Vec3 toolAxis(int index, Quat orientation, bool local) {
    return local ? rotate(orientation, axis(index)) : axis(index);
}
inline Vec3 arcball(float x, float y) {
    if (!std::isfinite(x) || !std::isfinite(y)) {
        return {0, 0, 1};
    }
    const float squared = x * x + y * y;
    if (!std::isfinite(squared)) {
        return {0, 0, 1};
    }
    return squared <= 1 ? Vec3{x, y, std::sqrt(std::max(0.f, 1 - squared))}
                        : normalize(Vec3{x, y, 0});
}
inline Quat between(Vec3 from, Vec3 to) {
    if (dot(from, from) < 1e-10f || dot(to, to) < 1e-10f) {
        return {};
    }
    from = normalize(from);
    to = normalize(to);
    const float cosine = std::clamp(dot(from, to), -1.f, 1.f);
    if (cosine < -1 + 1e-6f) {
        const auto perpendicular =
            cross(from, std::abs(from.x) < .8f ? Vec3{1, 0, 0} : Vec3{0, 1, 0});
        return axisAngle(perpendicular, kPi);
    }
    const auto vector = cross(from, to);
    return normalize(Quat{vector.x, vector.y, vector.z, 1 + cosine});
}
inline Quat snap(Quat rotation, float step) {
    rotation = normalize(rotation);
    if (!(step > 0) || !std::isfinite(step)) {
        return rotation;
    }
    if (rotation.w < 0) {
        rotation = {-rotation.x, -rotation.y, -rotation.z, -rotation.w};
    }
    const Vec3 vector{rotation.x, rotation.y, rotation.z};
    const float length = std::sqrt(dot(vector, vector));
    if (length < 1e-7f) {
        return {};
    }
    const float angle = 2 * std::atan2(length, rotation.w);
    return axisAngle(vector, std::round(angle / step) * step);
}
// A TRS representation cannot encode shear. Retain orientation and signed
// component lengths of the scaled basis, rather than silently claiming exact
// world-axis deformation for differently rotated nonuniform scales.
inline Vec3 scaledComponents(Quat orientation, Quat space, Vec3 ratio, Vec3 original) {
    float factors[3]{};
    for (int index = 0; index < 3; ++index) {
        const auto basis = rotate(inverse(space), rotate(orientation, axis(index))) * ratio;
        factors[index] = std::sqrt(dot(basis, basis));
    }
    return original * Vec3{factors[0], factors[1], factors[2]};
}
} // namespace QtViewportMath
