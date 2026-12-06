#pragma once
#include <Jolt/Jolt.h>

// Include Jolt/Jolt.h first, matching the library's required include order.
#include <Jolt/Core/Memory.h>
inline void installJoltMemory() {
    // Startup only, before factory/types, jobs, bodies, shapes or scratch.
    // Physics deliberately uses Jolt's normal system allocator, not the
    // engine's tag/total budget. Never change callbacks on a live native world:
    // all allocations must be freed by the allocator that created them.
    JPH::RegisterDefaultAllocator();
}
