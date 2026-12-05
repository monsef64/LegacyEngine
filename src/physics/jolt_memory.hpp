#pragma once
#include <Jolt/Jolt.h>

// Include Jolt/Jolt.h first, matching the library's required include order.
#include "memory/tracked_allocator.hpp"
#include <Jolt/Core/Memory.h>
inline void installJoltMemory() {
#ifndef JPH_DISABLE_CUSTOM_ALLOCATOR
    // Install once, before factory/types, scratch, jobs, bodies or shapes.
    // Keep installed through process teardown: worker frees and shared
    // Jolt type state can outlive an individual level/Physics instance.
    // Upstream Jolt is not exception-safe. The pinned memory fork admits job/
    // node pages and tree buffers before native update, and Physics supplies a
    // bounded scratch arena with no heap fallback. Allocation failures must be
    // caught at admission/collector boundaries, never by unwinding a whole job
    // or PhysicsSystem::Update. This is not a universal Jolt exception contract.
    JPH::Allocate = [](std::size_t bytes) -> void* {
        auto* p = LowMemory::ownedAllocate(LowMemory::Tag::Physics, bytes, 16);
        if (!p) {
            throw std::bad_alloc();
        }
        return p;
    };
    JPH::Reallocate = [](void* old, std::size_t, std::size_t bytes) -> void* {
        auto* p = old ? LowMemory::ownedReallocate(old, bytes)
                      : LowMemory::ownedAllocate(LowMemory::Tag::Physics, bytes, 16);
        if (!p && bytes) {
            throw std::bad_alloc();
        }
        return p;
    };
    JPH::Free = LowMemory::ownedFree;
    JPH::AlignedAllocate = [](std::size_t bytes, std::size_t alignment) -> void* {
        auto* p = LowMemory::ownedAllocate(LowMemory::Tag::Physics, bytes, alignment);
        if (!p) {
            throw std::bad_alloc();
        }
        return p;
    };
    JPH::AlignedFree = LowMemory::ownedFree;
#else
    JPH::RegisterDefaultAllocator(); // custom callbacks unavailable in this build
#endif
}
