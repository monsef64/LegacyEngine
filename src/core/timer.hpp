#pragma once
#include <algorithm>
#include <cmath>

// One countdown per GameObject. Only authored settings are serialized.
struct Timer {
    float duration = 1;
    bool enabled = true, loop = false, autoStart = false;
    float elapsed = 0;
    bool running = false, paused = false, initialized = false;
    bool valid() const {
        return std::isfinite(duration) && duration >= .001f && duration <= 1000000;
    }
    float remaining() const {
        return std::max(0.f, duration - elapsed);
    }
    void start() {
        elapsed = 0;
        running = true;
        paused = false;
        initialized = true;
    }
    void stop() {
        elapsed = 0;
        running = false;
        paused = false;
        initialized = true;
    }
    void reset() {
        elapsed = 0;
        initialized = true;
    }
    void pause() {
        if (running) {
            paused = true;
        }
    }
    void resume() {
        if (running) {
            paused = false;
        }
    }
    // Coalesce missed loop timeouts into one callback per frame (no catch-up flood).
    bool advance(float dt) {
        if (!initialized) {
            initialized = true;
            if (autoStart) {
                start();
            }
        }
        if (!enabled || !running || paused || !valid() || !std::isfinite(dt) || dt <= 0) {
            return false;
        }
        elapsed += dt;
        if (elapsed < duration) {
            return false;
        }
        if (loop) {
            elapsed = std::fmod(elapsed, duration);
        } else {
            elapsed = duration;
            running = false;
        }
        return true;
    }
};
