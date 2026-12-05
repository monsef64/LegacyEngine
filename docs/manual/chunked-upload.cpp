// Manual CPU copy driver for the progress helper used by async GL model uploads.
#include "core/upload_progress.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>
int main() {
    Streaming::Budget budget;
    budget.limits.bytes = 128 * 1024;
    budget.limits.operations = 8;
    budget.limits.time = std::chrono::hours(1);
    const std::size_t vertexBytes = 1024 * 1024 + 17, total = vertexBytes + 350001;
    std::vector<unsigned char> source(total), destination(total, 0);
    for (std::size_t i = 0; i < total; ++i) {
        source[i] = static_cast<unsigned char>(i * 17 + 3);
    }
    UploadProgress progress;
    unsigned frames = 0, copies = 0;
    while (progress.copied() < total) {
        budget.beginFrame();
        ++frames;
        while (progress.copied() < total) {
            const auto boundary = progress.copied() < vertexBytes ? vertexBytes : total;
            try {
                const auto count = progress.next(total, boundary, budget);
                const auto offset = progress.copied();
                Streaming::Work work(count, budget);
                assert(offset + count <= boundary);
                std::memcpy(destination.data() + offset, source.data() + offset, count);
                progress.commit(count);
                ++copies;
            } catch (const ResourceBudget::Deferred&) {
                break;
            }
        }
        assert(budget.stats().bytes <= budget.limits.bytes && budget.stats().oversizedBytes == 0);
    }
    assert(frames > 1 && copies > frames && destination == source);
    assert(progress.next(total, total, budget) == 0);
    {
        UploadProgress failed;
        budget.beginFrame();
        const auto count = failed.next(total, vertexBytes, budget);
        try {
            Streaming::Work work(count, budget);
            throw 1;
        } catch (int) {
        }
        assert(failed.copied() == 0); // failed GL calls must not commit a range
        bool deferred = false;
        try {
            failed.next(total, vertexBytes, budget);
        } catch (const ResourceBudget::Deferred&) {
            deferred = true;
        }
        assert(deferred);
        budget.beginFrame();
        assert(failed.next(total, vertexBytes, budget) == count);
    }
    std::cout
        << "CHUNKED_UPLOAD_OK strict per-frame bytes; oversized-first escape excluded; vertex/index boundary; exact copy; deferred resume; failed-copy noncommit\n";
}
