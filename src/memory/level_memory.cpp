#include "memory/level_memory.hpp"
namespace LowMemory {
namespace {
const LevelMemory* levels[16]{};
}
const LevelMemory* LevelMemory::registered(std::size_t i) noexcept {
    return i < 16 ? levels[i] : nullptr;
}
LevelMemory::LevelMemory(Budget& b, ResourceCache& c, std::size_t bytes, std::uint32_t max) noexcept
    : arena_(b, Tag::Level, bytes), cache_(c) {
    for (auto& entry : levels) {
        if (!entry) {
            entry = this;
            break;
        }
    }
    if (max > 65536) {
        return;
    }
    handles_ = static_cast<Handle*>(arena_.take(sizeof(Handle) * max, alignof(Handle)));
    if (handles_) {
        capacity_ = max;
        for (std::uint32_t i = 0; i < max; ++i) {
            new (handles_ + i) Handle{};
        }
    }
}
LevelMemory::~LevelMemory() {
    for (auto& entry : levels) {
        if (entry == this) {
            entry = nullptr;
        }
    }
    unload();
}
bool LevelMemory::hold(Handle h) noexcept {
    if (count_ == capacity_ || !cache_.retain(h)) {
        return false;
    }
    handles_[count_++] = h;
    return true;
}
void LevelMemory::loaded() noexcept {
    steady_ = arena_.used();
    loadPeak_ = arena_.peak();
}
void LevelMemory::unload() noexcept {
    for (std::uint32_t i = 0; i < count_; ++i) {
        cache_.release(handles_[i]);
    }
    count_ = capacity_ = 0;
    handles_ = nullptr;
    arena_.release();
}
} // namespace LowMemory
