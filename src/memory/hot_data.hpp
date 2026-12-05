#pragma once
#include "memory/arena.hpp"
#include "memory/handles.hpp"
namespace LowMemory {
// Example dense particle SoA. Arena owns arrays; this is a borrowed view. Whole
// array dies at arena reset. Dense indices aren't durable identity: systems must
// keep their own Pool handles if particles need external references.
struct ParticleSoA {
    float *x = nullptr, *y = nullptr, *z = nullptr, *vx = nullptr, *vy = nullptr, *vz = nullptr,
          *life = nullptr;
    std::uint32_t* rgba = nullptr;
    std::uint32_t count = 0, capacity = 0;
    static ParticleSoA create(Arena&, std::uint32_t max) noexcept;
    void update(float seconds) noexcept; // no heap calls, swap-remove expired
};
} // namespace LowMemory
