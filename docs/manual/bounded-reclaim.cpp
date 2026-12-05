// Display-free, manually invoked coordinator/backpressure exercise only.
#include "core/resource_budget.hpp"
#include "core/streaming_budget.hpp"
#include "memory/pending_resource.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n) {
    ++allocations;
    if (auto* p = std::malloc(n ? n : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void* operator new(std::size_t n, std::align_val_t value) {
    ++allocations;
    const auto alignment = static_cast<std::size_t>(value);
    if (n > SIZE_MAX - (alignment - 1)) {
        throw std::bad_alloc();
    }
#ifdef _WIN32
    auto* p = _aligned_malloc(n ? n : 1, alignment);
#else
    auto* p = std::aligned_alloc(alignment, ((n ? n : 1) + alignment - 1) & ~(alignment - 1));
#endif
    if (p) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(n, alignment);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    ::operator delete(p, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept {
    ::operator delete(p, a);
}

int main() {
    Diagnostics::detailed = false;
    ResourceBudget::Coordinator c;
    c.limit = {100, 100};
    int pinned = 0, idle = 0, incoming = 0;
    unsigned pinnedCalls = 0, idleCalls = 0;
    std::size_t idleBytes = 50;
    c.attach(&pinned, "pinned", [&] {
        ++pinnedCalls;
        return ResourceBudget::Usage{10, 0};
    });
    c.attach(&idle, "idle", [&] {
        ++idleCalls;
        idleBytes -= 10;
        return ResourceBudget::Usage{idleBytes, 0};
    });
    c.attach(&incoming, "incoming", {});
    const auto before = allocations.load();
    for (unsigned i = 0; i < 1000; ++i) {
        c.beginFrame();
        idleBytes = 50;
        c.report(&pinned, {10, 0});
        c.report(&idle, {50, 0});
        c.report(&incoming, {});
        c.admit(&incoming, {90, 0});
        c.report(&incoming, {90, 0});
        assert(c.usedReclaims() == 6 && c.remainingReclaims() == 2 && c.total().cpu == 100);
    }
    assert(allocations.load() == before && pinnedCalls == 1000 && idleCalls == 5000);
    c.beginFrame(2);
    idleBytes = 50;
    c.report(&pinned, {10, 0});
    c.report(&idle, {50, 0});
    c.report(&incoming, {});
    bool deferred = false;
    try {
        c.admit(&incoming, {90, 0});
    } catch (const ResourceBudget::Deferred&) {
        deferred = true;
    }
    assert(deferred && c.usedReclaims() == 2 && idleBytes == 40);
    const auto calls = idleCalls + pinnedCalls;
    try {
        c.reclaim(&idle);
        assert(false);
    } catch (const ResourceBudget::Deferred&) {
    }
    assert(idleCalls + pinnedCalls == calls); // own-cache recovery cannot bypass cap
    c.beginFrame();
    c.admit(&incoming, {90, 0});
    assert(idleBytes == 0);
    unsigned throwing = 0;
    int broken = 0;
    c.attach(&broken, "broken", [&]() -> ResourceBudget::Usage {
        ++throwing;
        throw std::runtime_error("manual failure");
    });
    c.beginFrame(1);
    try {
        c.reclaim(&broken);
        assert(false);
    } catch (const std::runtime_error&) {
    }
    assert(throwing == 1 && c.usedReclaims() == 1);
    c.beginFrame(0);
    bool oversized = false;
    try {
        c.admit(&incoming, {101, 0});
    } catch (const ResourceBudget::Deferred&) {
        assert(false);
    } catch (const std::runtime_error&) {
        oversized = true;
    }
    assert(oversized);
    std::promise<std::unique_ptr<int>> promise;
    LowMemory::PendingResource<std::unique_ptr<int>> pending(promise.get_future());
    promise.set_value(std::make_unique<int>(42));
    auto* decoded = pending.get().get();
    const auto readyCount = allocations.load();
    for (unsigned i = 0; i < 1000; ++i) {
        assert(pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready);
        assert(pending.get().get() == decoded && *pending.get() == 42);
    }
    assert(allocations.load() == readyCount);
    Streaming::Budget stream;
    stream.limits = {100, 2, std::chrono::microseconds(10)};
    const auto streamAllocs = allocations.load();
    for (unsigned i = 0; i < 1000; ++i) {
        stream.beginFrame();
        assert(stream.charge(60));
        assert(!stream.charge(41));
        assert(stream.charge(40));
        assert(!stream.charge(0));
        stream.beginFrame();
        assert(stream.charge(101)); // one oversized operation, then nothing else
        assert(stream.stats().oversizedBytes == 1);
        assert(!stream.charge(0));
        stream.beginFrame();
        stream.elapsed(std::chrono::microseconds(10));
        assert(!stream.charge(1));
        stream.beginFrame();
        assert(stream.charge(1));
    }
    assert(allocations.load() == streamAllocs);
    stream.beginFrame();
    stream.limits.operations = 0;
    assert(!stream.charge(1));
    stream.limits.operations = 2;
    stream.beginFrame();
    try {
        Streaming::Work work(50, stream);
        throw 42;
    } catch (int) {
    }
    assert(stream.stats().operations == 1 && stream.stats().bytes == 50);
    std::cout
        << "BOUNDED_RECLAIM_OK 1000 pressured admissions without global-new calls (diagnostics disabled); protected no-progress skip; shared callback cap; next-frame retry; throwing callback charged; move-only decode retained without retry allocations; 1000 streaming byte/time/operation/oversized/retry admissions without allocation; failed work charged\n";
}
