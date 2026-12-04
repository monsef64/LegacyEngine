// Display-free manual walkthrough of the actual renderer scheduling policy.
#include "animation/pose_throttle.hpp"
#include <iostream>
int main() {
    using namespace PoseThrottling;
    Animation animation;
    State state;
    enabled = false;
    if (intervalMs(1000, false) != 0) {
        return 1;
    }
    enabled = true;
    if (intervalMs(29, false) != 0 || intervalMs(30, false) != 33 || intervalMs(80, false) != 66 ||
        intervalMs(1000, true) != 0) {
        return 1;
    }
    if (!state.due(animation, 100, 66)) {
        return 1;
    }
    state.mark(animation, 100, 66);
    animation.time = .01f;
    if (state.due(animation, 120, 66) || !state.due(animation, 166, 66)) {
        return 1;
    }
    if (!state.due(animation, 120, 0) || !state.due(animation, 120, 33)) {
        return 1;
    }
    animation.blendWeight = .5f;
    if (!state.due(animation, 120, 66)) {
        return 1;
    }
    state.mark(animation, 120, 66);
    animation.blendWeight = 1;
    if (!state.due(animation, 121, 66)) {
        return 1;
    }
    state.mark(animation, 121, 66);
    ++animation.eventSequence[0];
    if (!state.due(animation, 122, 66)) {
        return 1;
    }
    state.mark(animation, 122, 66);
    animation.time = 0;
    if (!state.due(animation, 123, 66)) {
        return 1;
    }
    state.mark(animation, 123, 66);
    animation.modelAnimation = 1;
    if (!state.due(animation, 124, 66)) {
        return 1;
    }
    state.mark(animation, 124, 66);
    animation.commands.push_back({AnimationAction::Play});
    if (!state.due(animation, 125, 66)) {
        return 1;
    }
    animation.commands.clear();
    animation.blendFrozenPose.push_back({});
    if (!state.due(animation, 125, 66)) {
        return 1;
    }
    animation.blendFrozenPose.clear();
    ++animation.eventInstance;
    if (!state.due(animation, 125, 66)) {
        return 1;
    }
    // A second camera nearer the object forces an immediate refresh; a far
    // camera afterwards can reuse that newer pose, without running the clock.
    state.mark(animation, 125, 66);
    if (!state.due(animation, 125, 0)) {
        return 1;
    }
    state.mark(animation, 125, 0);
    if (state.due(animation, 125, 66)) {
        return 1;
    }
    if (!state.due(animation, 124, 66)) {
        return 1;
    }
    enabled = false;
    std::cout
        << "POSE_THROTTLE_OK distance tiers; cadence; exemption/near-view refresh; crossfade completion; events; rewind; clip/restart; commands; clock rollback\n";
}
