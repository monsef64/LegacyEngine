#include "memory/resource_lease.hpp"
#include <stdexcept>
#include <utility>
namespace LowMemory {
ResourceLease::ResourceLease(std::shared_ptr<LeaseDomain> domain,
                             std::array<Handle, 4> handles,
                             std::uint32_t key)
    : domain_(std::move(domain)), key_(key) {
    auto state = domain_;
    if (!state) {
        return;
    }
    std::lock_guard<std::mutex> lock(state->mutex);
    if (!state->cache) {
        domain_.reset();
        return;
    }
    for (unsigned i = 0; i < handles.size(); ++i) {
        if (handles[i] && !state->cache->retain(handles[i])) {
            for (auto held : handles_) {
                if (held) {
                    state->cache->release(held);
                }
            }
            handles_ = {};
            domain_.reset();
            throw std::runtime_error("Cannot retain resource lease");
        }
        handles_[i] = handles[i];
    }
}
ResourceLease::ResourceLease(const ResourceLease& other)
    : ResourceLease(other.domain_, other.handles_, other.key_) {}
ResourceLease& ResourceLease::operator=(const ResourceLease& other) {
    if (this != &other) {
        ResourceLease copy(other);
        *this = std::move(copy);
    }
    return *this;
}
ResourceLease::ResourceLease(ResourceLease&& other) noexcept
    : domain_(std::move(other.domain_)), handles_(other.handles_), key_(other.key_) {
    other.handles_ = {};
    other.key_ = UINT32_MAX;
}
ResourceLease& ResourceLease::operator=(ResourceLease&& other) noexcept {
    if (this != &other) {
        drop();
        domain_ = std::move(other.domain_);
        handles_ = other.handles_;
        key_ = other.key_;
        other.handles_ = {};
        other.key_ = UINT32_MAX;
    }
    return *this;
}
void ResourceLease::drop() noexcept {
    auto state = std::move(domain_);
    if (state) {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (state->cache) {
            for (auto h : handles_) {
                if (h) {
                    state->cache->release(h);
                }
            }
        }
    }
    handles_ = {};
    domain_.reset();
    key_ = UINT32_MAX;
}
ResourceLease::~ResourceLease() {
    drop();
}
} // namespace LowMemory
