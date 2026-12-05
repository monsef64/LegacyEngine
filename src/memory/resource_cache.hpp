#pragma once
#include "memory/arena.hpp"
#include "memory/handles.hpp"
#include <mutex>
namespace LowMemory {
enum class ResourceKind : std::uint8_t { Mesh, Texture, Material, Shader };
struct ResourceKey {
    std::uint32_t id = 0;
    ResourceKind kind = ResourceKind::Mesh;
};
// A payload owns the backend resource (e.g. GLuint); CPU decoded data must be
// discarded by the loader before returning. Persistent CPU ownership is allowed
// only within the declared reservation. No client may free payloads itself.
struct Payload {
    std::uintptr_t object = 0;
    std::size_t cpuBytes = 0, gpuBytes = 0;
};
enum class LoadResult : std::uint8_t { Pending, Ready, Failed };
struct CacheStats {
    std::uint64_t hits = 0, misses = 0;
    std::uint32_t live = 0, queued = 0;
    std::size_t gpuBytes = 0;
};
class ResourceCache {
    enum class State : std::uint8_t { Free, Queued, Loading, Ready, Failed, Retired };
    struct Slot {
        Payload payload;
        std::size_t reservation = 0;
        std::uint64_t touched = 0;
        ResourceKey key;
        std::uint32_t refs = 0;
        std::uint16_t generation = 1;
        State state = State::Free;
    };
    mutable std::mutex mutex_;
    Budget& budget_;
    Arena& scratch_;
    Slot* slots_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint64_t clock_ = 0;
    CacheStats stats_{};
    void* context_ = nullptr;
    static Tag tag(ResourceKind) noexcept;
    bool valid(Handle) const noexcept;
    void dispose(std::uint32_t) noexcept;

  public:
    // Ref updates are synchronized for independent lease copies. Loading/pump,
    // scratch and GPU lifetime remain owner/render-thread operations.
    // Loader/destroy run on render thread. Callbacks must not throw, allocate
    // transient heap data, retain scratch pointers or call back into this cache.
    // Pending loaders retain partial state in payload and must support destroy.
    using Loader = LoadResult (*)(void*, ResourceKey, Payload&, Arena&) noexcept;
    using Destroy = void (*)(void*, ResourceKey, Payload&) noexcept;

  private:
    Loader load_;
    Destroy destroy_;

  public:
    ResourceCache(
        Budget&, Arena&, std::uint32_t slots, Loader, Destroy, void* context = nullptr) noexcept;
    ~ResourceCache(); // GPU context MUST still be current; forcibly releases all
    ResourceCache(const ResourceCache&) = delete;
    ResourceCache& operator=(const ResourceCache&) = delete;
    Handle request(ResourceKey, std::size_t maxPersistentCpuBytes) noexcept;
    // Transfer an already uploaded resource. On failure the caller STILL owns it.
    // Key must be unique; returned handle owns one reference. No heap allocation.
    Handle adopt(ResourceKey, Payload, std::size_t maxPersistentCpuBytes = 0) noexcept;
    // Borrow an adopted ready handle, without retaining; main-thread only.
    Handle findPayload(ResourceKind,
                       std::uintptr_t object,
                       std::uint32_t keyMask = 0,
                       std::uint32_t keyValue = 0) noexcept;
    bool reportGpuBytes(Handle, std::size_t bytes) noexcept;
    std::uint32_t references(Handle) const noexcept;
    bool retain(Handle) noexcept;
    bool release(Handle) noexcept;       // zero refs queues destruction; no callback here
    const Payload* get(Handle) noexcept; // transient borrow; ready resources only
    // At most maxOperations callback invocations. Byte-limited cooperative work
    // is the loader's responsibility; a single GL upload cannot be preempted.
    void pump(std::uint32_t maxOperations) noexcept;
    CacheStats stats() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return stats_;
    }
    static const ResourceCache* registered(std::size_t index) noexcept; // 16 diagnostic slots
};
} // namespace LowMemory
