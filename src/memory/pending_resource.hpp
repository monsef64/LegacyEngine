#pragma once
#include <chrono>
#include <future>
#include <optional>
#include <utility>
namespace LowMemory {
// Keeps a worker result resident across admission backpressure. No copying of
// decoded payloads or reconstruction of promises on retry. Caller erases the
// owning queue entry after successful publication or a terminal error.
template <class T> class PendingResource {
    std::future<T> future_;
    std::optional<T> decoded_;

  public:
    PendingResource(std::future<T>&& future) noexcept : future_(std::move(future)) {}
    PendingResource(PendingResource&&) = default;
    PendingResource& operator=(PendingResource&&) = default;
    template <class Rep, class Period>
    std::future_status wait_for(const std::chrono::duration<Rep, Period>& timeout) {
        return decoded_ ? std::future_status::ready : future_.wait_for(timeout);
    }
    bool consumedWithoutResult() const noexcept {
        return !decoded_ && !future_.valid();
    }
    void wait() {
        if (!decoded_) {
            future_.wait();
        }
    }
    // Owner-thread inspection for cancellation; never consumes or waits on a worker.
    T* retained() noexcept {
        return decoded_ ? &*decoded_ : nullptr;
    }
    T& get() {
        if (!decoded_) {
            decoded_.emplace(future_.get());
        }
        return *decoded_;
    }
};
} // namespace LowMemory
