#pragma once
#include "models/skeleton_pose.hpp"

// Draw-local identity, retained backing. Never dereference identity pointers from
// an earlier draw: beginDraw invalidates the active prefix without freeing it.
class DrawPoseCache {
    struct Entry {
        const SkeletonPose* skeleton = nullptr;
        const Animation* animation = nullptr;
        std::vector<Mat4> matrices;
    };
    static constexpr std::size_t maxEntries = 256;
    std::vector<Entry> entries_;
    std::size_t active_ = 0;
    SkeletonPose::Workspace workspace_;
    std::vector<Mat4> overflow_;

  public:
    void beginDraw() noexcept {
        active_ = 0;
    }
    const std::vector<Mat4>& evaluate(const SkeletonPose& skeleton, const Animation& animation) {
        for (std::size_t i = 0; i < active_; ++i) {
            const auto& entry = entries_[i];
            if (entry.skeleton == &skeleton && entry.animation == &animation) {
                return entry.matrices;
            }
        }
        // Bounded cache, not a scene-size limit. Overflow evaluates uncached into
        // reusable backing. The returned reference lasts until the next evaluate.
        if (active_ == maxEntries) {
            skeleton.evaluateInto(animation, workspace_, overflow_);
            return overflow_;
        }
        if (active_ == entries_.size()) {
            entries_.emplace_back();
        }
        auto& entry = entries_[active_];
        skeleton.evaluateInto(animation, workspace_, entry.matrices);
        entry.skeleton = &skeleton;
        entry.animation = &animation;
        ++active_; // publish only a successful evaluation
        return entry.matrices;
    }
    std::size_t storageBytes() const noexcept {
        auto bytes =
            entries_.capacity() * sizeof(Entry) + overflow_.capacity() * sizeof(Mat4) +
            (workspace_.target.capacity() + workspace_.from.capacity()) * sizeof(ModelTRS) +
            workspace_.affected.capacity();
        for (const auto& entry : entries_) {
            bytes += entry.matrices.capacity() * sizeof(Mat4);
        }
        return bytes;
    }
    void clear() noexcept {
        active_ = 0;
        std::vector<Entry>{}.swap(entries_);
        std::vector<Mat4>{}.swap(overflow_);
        workspace_ = {};
    }
};
