#pragma once
#include "memory/resource_cache.hpp"
namespace LowMemory {
// Level owns arena and exactly one retained reference per entry (duplicates are
// allowed). Cache and budget must outlive level. unload releases handles first,
// then returns the entire arena backing block. Cache pump performs GL frees.
// unload() is terminal; construct a fresh LevelMemory for the next level.
class LevelMemory {
    Arena arena_;
    ResourceCache& cache_;
    Handle* handles_ = nullptr;
    std::uint32_t count_ = 0, capacity_ = 0;
    std::size_t steady_ = 0, loadPeak_ = 0;

  public:
    LevelMemory(Budget&, ResourceCache&, std::size_t bytes, std::uint32_t maxHandles) noexcept;
    ~LevelMemory();
    LevelMemory(const LevelMemory&) = delete;
    LevelMemory& operator=(const LevelMemory&) = delete;
    Arena& arena() noexcept {
        return arena_;
    }
    bool hold(Handle) noexcept; // retains; caller still owns original reference
    void loaded() noexcept;     // sample once after load, before the frame scratch reset
    void unload() noexcept;
    std::size_t arenaUsed() const noexcept {
        return arena_.used();
    }
    static const LevelMemory* registered(std::size_t) noexcept; // 16 diagnostic slots
    std::size_t steady() const noexcept {
        return steady_;
    }
    std::size_t loadPeak() const noexcept {
        return loadPeak_;
    }
};
} // namespace LowMemory
