// Manually invoked shared staging lifetime exercise; no automated target.
#include "memory/pending_resource.hpp"
#include "memory/staging_reservation.hpp"
#include <cassert>
#include <future>
#include <iostream>
#include <thread>
#include <vector>
struct Image {
    LowMemory::StagingReservation staging;
    std::vector<unsigned char> pixels;
};
int main() {
    using namespace LowMemory;
    auto& budget = coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto original = budget.usage(Tag::Staging);
    {
        StagingReservation busy;
        busy.reserve(original.limit);
        std::thread competitor([] {
            bool deferred = false;
            try {
                StagingReservation other;
                other.reserve(1);
            } catch (const ResourceBudget::Deferred&) {
                deferred = true;
            }
            assert(deferred);
        });
        competitor.join();
        bool oversized = false;
        try {
            StagingReservation other;
            other.reserve(1, original.limit);
        } catch (const std::length_error&) {
            oversized = true;
        }
        assert(oversized);
    }
    assert(budget.current() == baseline);
    for (int i = 0; i < 1000; ++i) {
        StagingReservation first;
        first.reserve(4096);
        StagingReservation second(std::move(first));
        assert(first.bytes() == 0 && second.bytes() == 4096);
        StagingReservation third;
        third = std::move(second);
        assert(second.bytes() == 0 && third.bytes() == 4096);
    }
    assert(budget.current() == baseline);
    {
        std::promise<Image> promise;
        PendingResource<Image> pending(promise.get_future());
        Image image;
        image.staging.reserve(4096);
        image.pixels.resize(4096, 42);
        promise.set_value(std::move(image));
        auto& ready = pending.get();
        assert(ready.pixels[0] == 42 && !pending.consumedWithoutResult());
        assert(budget.current() == baseline + 4096);
        assert(&pending.get() == &ready); // no second allocation/redecode on retry
    }
    assert(budget.current() == baseline);
    {
        std::promise<Image> promise;
        PendingResource<Image> pending(promise.get_future());
        promise.set_exception(std::make_exception_ptr(ResourceBudget::Deferred{}));
        try {
            pending.get();
            assert(false);
        } catch (const ResourceBudget::Deferred&) {
        }
        assert(pending.consumedWithoutResult()); // callers must erase/requeue this node
    }
    {
        std::packaged_task<Image()> decode([] {
            Image image;
            image.staging.reserve(1024);
            image.pixels.resize(1024);
            return image;
        });
        auto abandoned = decode.get_future();
        abandoned = {}; // cancelled consumer; task remains independent
        std::thread worker(std::move(decode));
        worker.join();
    }
    assert(budget.current() == baseline);
    assert(budget.usage(Tag::Staging).blocks == original.blocks);
    std::cout
        << "STAGING_MEMORY_OK shared worker admission; terminal oversize vs transient pressure; 1000 moves; retained publication retry; consumed-exception requeue; cancelled-worker cleanup; clean tracking\n";
}
