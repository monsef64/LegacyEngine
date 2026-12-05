#pragma once
#include "memory/tracked_allocator.hpp"
#include <cstdint>
#include <vector>
namespace LowMemory {
// Per-thread, reusable mutation snapshots. Eight independently nested traversals;
// packed identities survive dense relocation and destruction/reuse of entities.
// reserveTraversalScratch is setup-only; seal prevents all later growth. Without
// explicit sealing, a new high-water count can allocate (not a hard frame guarantee).
void reserveTraversalScratch(std::size_t entities, unsigned nesting = 2, bool seal = false);
void releaseTraversalScratch(); // only with no active scopes; returns tracked backing
class TraversalSnapshot {
  public:
    using Values = std::vector<std::uint32_t, TrackedAllocator<std::uint32_t, Tag::Frame>>;

  private:
    Values* values_ = nullptr;

  public:
    explicit TraversalSnapshot(std::size_t count);
    ~TraversalSnapshot();
    TraversalSnapshot(const TraversalSnapshot&) = delete;
    TraversalSnapshot& operator=(const TraversalSnapshot&) = delete;
    Values& values() noexcept {
        return *values_;
    }
};
} // namespace LowMemory
