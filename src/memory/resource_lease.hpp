#pragma once
#include "memory/resource_cache.hpp"
#include <array>
#include <memory>
namespace LowMemory {
// Lease retain/release and domain teardown are synchronized for worker-copied
// payload cleanup. Cache loading/pumping and GPU destruction stay on render thread.
// Late World/Undo destruction releases CPU state, never a dangling GL pointer.
struct LeaseDomain {
    mutable std::mutex mutex;
    ResourceCache* cache = nullptr;
    void invalidate() noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        cache = nullptr;
    }
    bool live() const noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        return cache != nullptr;
    }
};
class ResourceLease {
    std::shared_ptr<LeaseDomain> domain_;
    std::array<Handle, 4> handles_{};
    std::uint32_t key_ = UINT32_MAX;
    void drop() noexcept;

  public:
    ResourceLease() = default;
    ResourceLease(std::shared_ptr<LeaseDomain>, std::array<Handle, 4>, std::uint32_t);
    ResourceLease(const ResourceLease&);
    ResourceLease& operator=(const ResourceLease&);
    ResourceLease(ResourceLease&&) noexcept;
    ResourceLease& operator=(ResourceLease&&) noexcept;
    ~ResourceLease();
    bool matches(const std::shared_ptr<LeaseDomain>& domain, std::uint32_t key) const noexcept {
        return domain_ && domain_ == domain && domain_->live() && key_ == key;
    }
    bool matchesHandles(const std::shared_ptr<LeaseDomain>& domain,
                        const std::array<Handle, 4>& handles) const noexcept {
        if (!domain_ || domain_ != domain || !domain_->live()) {
            return false;
        }
        for (unsigned i = 0; i < handles.size(); ++i) {
            if (handles_[i].value != handles[i].value) {
                return false;
            }
        }
        return true;
    }
    explicit operator bool() const noexcept {
        return domain_ && domain_->live();
    }
};
} // namespace LowMemory
