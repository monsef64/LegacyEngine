#include "memory/hot_data.hpp"
#include <cmath>
#include <new>
namespace LowMemory {
ParticleSoA ParticleSoA::create(Arena& a, std::uint32_t max) noexcept {
    ParticleSoA p;
    if (!max || std::size_t(max) > SIZE_MAX / 32) {
        return p;
    }
    auto* data =
        static_cast<float*>(a.take(std::size_t(max) * sizeof(float) * 8, alignof(std::uint32_t)));
    if (!data) {
        return p;
    }
    p.x = data;
    p.y = p.x + max;
    p.z = p.y + max;
    p.vx = p.z + max;
    p.vy = p.vx + max;
    p.vz = p.vy + max;
    p.life = p.vz + max;
    p.rgba = reinterpret_cast<std::uint32_t*>(p.life + max);
    // Begin trivial object lifetimes explicitly in C++17 raw arena storage.
    for (std::size_t i = 0; i < std::size_t(max) * 7; ++i) {
        new (data + i) float;
    }
    for (std::uint32_t i = 0; i < max; ++i) {
        new (p.rgba + i) std::uint32_t;
    }
    p.capacity = max;
    return p;
}
void ParticleSoA::update(float dt) noexcept {
    if (!std::isfinite(dt) || dt < 0) {
        return;
    }
    for (std::uint32_t i = 0; i < count;) {
        life[i] -= dt;
        if (life[i] <= 0) {
            auto last = --count;
            x[i] = x[last];
            y[i] = y[last];
            z[i] = z[last];
            vx[i] = vx[last];
            vy[i] = vy[last];
            vz[i] = vz[last];
            life[i] = life[last];
            rgba[i] = rgba[last];
        } else {
            x[i] += vx[i] * dt;
            y[i] += vy[i] * dt;
            z[i] += vz[i] * dt;
            ++i;
        }
    }
}
} // namespace LowMemory
