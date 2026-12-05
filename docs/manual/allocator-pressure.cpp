// Owner-thread recovery after a worker's tracked allocation admission failure.
#include "core/resource_budget.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <thread>
int main() {
    constexpr std::size_t MiB = 1024 * 1024;
    LowMemory::Budget budget;
    budget.logger = nullptr;
    assert(budget.acquire(LowMemory::Tag::Meshes, 14 * MiB));
    assert(budget.acquire(LowMemory::Tag::Documents, 30 * MiB));
    assert(budget.acquire(LowMemory::Tag::Physics, 30 * MiB));
    assert(budget.acquire(LowMemory::Tag::Level, 20 * MiB));
    ResourceBudget::Coordinator coordinator;
    const auto owner = std::this_thread::get_id();
    int pinned = 0, idle = 0;
    unsigned attempts = 0;
    std::size_t idleBytes = 14 * MiB;
    coordinator.attach(&pinned, "protected active", [&] {
        assert(std::this_thread::get_id() == owner);
        ++attempts;
        return ResourceBudget::Usage{30 * MiB, 0};
    });
    coordinator.attach(&idle, "idle mesh CPU", [&] {
        assert(std::this_thread::get_id() == owner);
        ++attempts;
        budget.release(LowMemory::Tag::Meshes, idleBytes);
        idleBytes = 0;
        return ResourceBudget::Usage{};
    });
    coordinator.report(&pinned, {30 * MiB, 0});
    coordinator.report(&idle, {14 * MiB, 0});
    std::thread worker([&] { assert(!budget.acquire(LowMemory::Tag::Staging, 4 * MiB)); });
    worker.join();
    // One callback/frame: the protected callback cannot monopolize the next frame.
    coordinator.beginFrame(1);
    coordinator.recoverPressure(budget);
    assert(attempts == 1 && !budget.fits(LowMemory::Tag::Staging, 4 * MiB));
    coordinator.beginFrame(1);
    coordinator.recoverPressure(budget);
    assert(attempts == 2 && idleBytes == 0);
    assert(budget.acquire(LowMemory::Tag::Staging, 4 * MiB));
    budget.release(LowMemory::Tag::Staging, 4 * MiB);
    // Oversized terminal requests must not trigger pointless eviction rounds.
    assert(!budget.acquire(LowMemory::Tag::Staging, 65 * MiB));
    const auto before = attempts;
    coordinator.beginFrame(8);
    coordinator.recoverPressure(budget);
    assert(attempts == before);
    // No-progress callbacks remain bounded, not a busy retry loop.
    assert(!budget.acquire(LowMemory::Tag::Physics, 4 * MiB));
    coordinator.recoverPressure(budget);
    assert(attempts == before + 1);
    budget.release(LowMemory::Tag::Documents, 30 * MiB);
    budget.release(LowMemory::Tag::Physics, 30 * MiB);
    budget.release(LowMemory::Tag::Level, 20 * MiB);
    assert(budget.clean());
    std::cout
        << "ALLOCATOR_PRESSURE_OK worker signal; owner-thread eviction; one-callback frames; bounded protected/no-progress handling; terminal oversized rejection; clean teardown\n";
}
