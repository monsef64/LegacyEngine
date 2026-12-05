// Manually invoked real Jolt allocator/scratch exercise; no test target.
#include <Jolt/Jolt.h>

#include "physics/jolt_memory.hpp"
#include <Jolt/Core/TempAllocator.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <thread>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto blocks = budget.usage(LowMemory::Tag::Physics).blocks;
    installJoltMemory();
#ifndef JPH_DISABLE_CUSTOM_ALLOCATOR
    {
        JPH::TempAllocatorImplWithMallocFallback scratch(1024);
        assert(budget.current() >= baseline + 1024);
        auto* a = scratch.Allocate(64);
        auto* b = scratch.Allocate(4096); // fallback must use tracked callbacks too
        scratch.Free(b, 4096);
        scratch.Free(a, 64);
    }
    for (unsigned alignment : {16u, 32u, 64u, 256u}) {
        auto* p = static_cast<unsigned char*>(JPH::AlignedAllocate(513, alignment));
        assert(reinterpret_cast<std::uintptr_t>(p) % alignment == 0);
        std::memset(p, 42, 513);
        auto* grown = static_cast<unsigned char*>(LowMemory::ownedReallocate(p, 1025));
        assert(grown && reinterpret_cast<std::uintptr_t>(grown) % alignment == 0);
        assert(grown[512] == 42);
        assert(!LowMemory::ownedReallocate(grown, SIZE_MAX));
        assert(grown[512] == 42);
        std::thread freeWorker([grown] { JPH::AlignedFree(grown); });
        freeWorker.join();
    }
    for (unsigned i = 0; i < 1000; ++i) {
        auto* p = static_cast<unsigned char*>(JPH::Allocate(128));
        p[127] = 17;
        p = static_cast<unsigned char*>(JPH::Reallocate(p, 128, 256));
        assert(p[127] == 17);
        JPH::Free(p);
    }
    assert(!LowMemory::ownedAllocate(LowMemory::Tag::Physics, SIZE_MAX, 64));
    assert(!LowMemory::ownedAllocate(LowMemory::Tag::Physics, 128, 3));
    assert(budget.current() == baseline);
    assert(budget.usage(LowMemory::Tag::Physics).blocks == blocks);
    std::cout
        << "PHYSICS_MEMORY_OK real Jolt scratch/fallback; 1000 realloc/free cycles; alignment; rejected resize preserves data; worker free; clean tracking\n";
#else
    std::cout << "PHYSICS_MEMORY_UNSUPPORTED custom allocator disabled\n";
#endif
}
