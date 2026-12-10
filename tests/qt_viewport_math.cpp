// Opt-in, standalone CPU validation. Not wired to automatic CI or smoke runs.
#include "editor_qt/viewport_math.hpp"
#include "scene/camera.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
unsigned checks = 0;
void require(bool value, const char* description) {
    ++checks;
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}
bool close(float a, float b, float tolerance = .0003f) {
    return std::abs(a - b) <= tolerance;
}
bool close(Vec3 a, Vec3 b, float tolerance = .0003f) {
    return close(a.x, b.x, tolerance) && close(a.y, b.y, tolerance) && close(a.z, b.z, tolerance);
}
} // namespace
int main() {
    using namespace QtViewportMath;
    OrbitCamera camera;
    camera.target = {2, -1, 4};
    camera.distance = 8;
    const auto eyeBeforeLook = camera.position();
    camera.look(135, -42);
    require(close(camera.position(), eyeBeforeLook), "free-look keeps the camera eye fixed");
    const auto edgeOn = visibleAxisOffset(0, 0, 20, 80);
    require(close(std::hypot(edgeOn.x, edgeOn.y), 20), "edge-on gizmo axis keeps a visible handle");
    const auto shortAxis = visibleAxisOffset(3, 4, 20, 80);
    require(close(shortAxis.x, 12) && close(shortAxis.y, 16),
            "short projected axis is lengthened without changing direction");
    const auto longAxis = visibleAxisOffset(60, 80, 20, 80);
    require(close(longAxis.x, 48) && close(longAxis.y, 64),
            "extreme projected axis is bounded");
    require(close(pointSegmentDistanceSquared(5, 3, 0, 0, 10, 0), 9),
            "gizmo hit test uses point-to-segment distance");
    require(close(pointSegmentDistanceSquared(5, 3, 2, 2, 2, 2), 10),
            "degenerate gizmo segment remains hit-testable");
    require(close(arcball(0, 0), {0, 0, 1}), "arcball center");
    require(close(arcball(1, 0), {1, 0, 0}), "arcball rim");
    require(close(arcball(4, 0), {1, 0, 0}), "arcball exterior clamp");
    require(close(arcball(std::numeric_limits<float>::infinity(), 0), {0, 0, 1}),
            "nonfinite arcball input");
    require(close(rotate(between({0, 0, 1}, {1, 0, 0}), {0, 0, 1}), {1, 0, 0}),
            "quarter-turn arcball");
    require(close(rotate(between({1, 0, 0}, {-1, 0, 0}), {1, 0, 0}), {-1, 0, 0}),
            "antipodal arcball");
    require(close(rotate(between({}, {1, 0, 0}), {1, 2, 3}), {1, 2, 3}),
            "degenerate rotation is identity");
    const auto quarter = axisAngle({0, 0, 1}, radians(90));
    require(close(toolAxis(0, quarter, false), {1, 0, 0}), "world axes stay fixed");
    require(close(toolAxis(0, quarter, true), {0, 1, 0}), "local X follows orientation");
    require(close(toolAxis(1, quarter, true), {-1, 0, 0}), "local Y follows orientation");
    require(close(rotate(snap(axisAngle({0, 0, 1}, radians(14)), radians(15)), {1, 0, 0}),
                  {std::cos(radians(15)), std::sin(radians(15)), 0}),
            "15-degree snapping");
    require(close(scaledComponents(quarter, {}, {2, 1, 1}, {-2, 3, 4}), {-2, 6, 4}),
            "world scaling projects rotated basis");
    require(close(scaledComponents(quarter, quarter, {2, 1, 1}, {-2, 3, 4}), {-4, 3, 4}),
            "local scaling retains signed axes");
    require(close(scaledComponents(quarter, {}, {3, 3, 3}, {-2, 3, 4}), {-6, 9, 12}),
            "uniform scaling retains ratios");
    require(close(scaledComponents(quarter, {}, {2, 1, 1}, {0, 0, 0}), {0, 0, 0}),
            "zero authored scales stay zero");
    for (int x = -12; x <= 12; ++x) {
        for (int y = -12; y <= 12; ++y) {
            const auto from = arcball(x / 10.f, y / 10.f);
            const auto to = arcball(-y / 10.f, x / 10.f);
            require(close(dot(from, from), 1), "sphere mapping stays unit length");
            require(close(rotate(between(from, to), from), to, .002f),
                    "arcball rotation maps source to destination");
        }
    }
    for (int degrees = 0; degrees < 360; degrees += 7) {
        const auto orientation = axisAngle({1, 2, 3}, radians(float(degrees)));
        const auto x = toolAxis(0, orientation, true), y = toolAxis(1, orientation, true),
                   z = toolAxis(2, orientation, true);
        require(close(dot(x, y), 0) && close(cross(x, y), z), "local frame stays orthonormal");
        require(
            close(scaledComponents(orientation, orientation, {2, 3, 4}, {-2, 3, -4}), {-4, 9, -16}),
            "local scale basis consistency");
    }
    std::printf("PASS: %u viewport math checks (CPU only; no Qt/GL/smoke launch)\n", checks);
}
