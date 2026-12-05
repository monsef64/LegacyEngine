#pragma once
#include "animation/animation_component.hpp"
#include <cassert>

// Detach the frame's commands while leaving requests made during processing in
// the producer queue. Return empty backing on normal/exceptional exit so the
// next frame can enqueue without reacquiring the same vector allocation.
class AnimationCommandBatch {
    std::vector<AnimationCommand>& queue_;
    std::vector<AnimationCommand> commands_;

  public:
    explicit AnimationCommandBatch(std::vector<AnimationCommand>& queue) noexcept : queue_(queue) {
        commands_.swap(queue_);
    }
    AnimationCommandBatch(const AnimationCommandBatch&) = delete;
    AnimationCommandBatch& operator=(const AnimationCommandBatch&) = delete;
    ~AnimationCommandBatch() noexcept {
        if (queue_.empty()) {
            commands_.clear();
            if (commands_.capacity() > queue_.capacity()) {
                commands_.swap(queue_);
            }
        }
    }
    const std::vector<AnimationCommand>& commands() const noexcept {
        return commands_;
    }
    void deferFrom(std::size_t first) {
        assert(first <= commands_.size());
        if (queue_.empty()) {
            commands_.erase(commands_.begin(), commands_.begin() + first);
            commands_.swap(queue_);
        } else {
            // Preserve deferred-before-new ordering if processing gains callbacks.
            queue_.insert(queue_.begin(), commands_.begin() + first, commands_.end());
        }
    }
};
