#pragma once
#include "animation/animation_component.hpp"
#include <cmath>

namespace PoseThrottling {
inline bool enabled = false;
// Renderer-only policy. Never throttle gameplay tracks, clocks, events or bone
// attachments. Held visual poses deliberately trade smoothness for lower cost.
inline unsigned intervalMs(float distance, bool exempt) {
    if (!enabled || exempt || !std::isfinite(distance) || distance < 30.f) {
        return 0;
    }
    return distance < 80.f ? 33 : 66;
}
struct State {
    bool sampled = false;
    std::uint64_t lastMs = 0, instance = 0;
    unsigned interval = 0;
    int clip = -1;
    float time = 0, blend = 1;
    std::array<unsigned, 6> events{};
    bool due(const Animation& a, std::uint64_t now, unsigned rate) const {
        return !sampled || !rate || rate < interval || instance != a.eventInstance ||
               clip != a.modelAnimation || events != a.eventSequence || blend != a.blendWeight ||
               a.time < time || !a.commands.empty() || a.blendWeight < 1 ||
               !a.blendFrozenPose.empty() || now < lastMs || now - lastMs >= rate;
    }
    void mark(const Animation& a, std::uint64_t now, unsigned rate) {
        sampled = true;
        lastMs = now;
        instance = a.eventInstance;
        interval = rate;
        clip = a.modelAnimation;
        time = a.time;
        blend = a.blendWeight;
        events = a.eventSequence;
    }
};
} // namespace PoseThrottling
