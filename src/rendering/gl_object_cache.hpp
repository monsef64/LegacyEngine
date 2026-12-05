#pragma once
#include "memory/resource_cache.hpp"
#include "memory/resource_lease.hpp"
#include <cstdint>

// Render-thread/context-affine ownership. A GLuint is a borrow; the generation
// handle carries one strong ref. Different object namespaces may reuse a GLuint.
// Delete this owner before destroying its GL context. No calls allocate after
// construction; capacity is fixed and failure never takes ownership from caller.
class GlObjectCache {
  public:
    enum class Type : std::uint8_t { Buffer, VertexArray, Program, Texture };

  private:
    LowMemory::Arena scratch_;
    LowMemory::ResourceCache cache_;
    std::uint32_t serial_ = 0;
    std::shared_ptr<LowMemory::LeaseDomain> domain_;
    static LowMemory::LoadResult
    unusedLoad(void*, LowMemory::ResourceKey, LowMemory::Payload&, LowMemory::Arena&) noexcept;
    static void destroy(void*, LowMemory::ResourceKey, LowMemory::Payload&) noexcept;

  public:
    explicit GlObjectCache(std::uint32_t capacity = 4096) noexcept;
    ~GlObjectCache();
    LowMemory::ResourceLease lease(std::uint32_t key, std::array<LowMemory::Handle, 4> handles);
    bool owns(const LowMemory::ResourceLease& lease, std::uint32_t key) const noexcept {
        return lease.matches(domain_, key);
    }
    std::uint32_t references(LowMemory::Handle h) const noexcept {
        return cache_.references(h);
    }
    // A known object is shared/retained; a new object is adopted. Only pass live
    // objects from this context. VAOs/programs are not buffers, even for same ID.
    LowMemory::Handle adopt(Type, std::uint32_t object, std::size_t gpuBytes = 0) noexcept;
    bool retain(LowMemory::Handle) noexcept;
    bool release(LowMemory::Handle) noexcept; // deferred until pump
    bool resized(LowMemory::Handle, std::size_t gpuBytes) noexcept;
    void pump(std::uint32_t maxDeletes) noexcept;
    LowMemory::CacheStats stats() const noexcept {
        return cache_.stats();
    }
};
