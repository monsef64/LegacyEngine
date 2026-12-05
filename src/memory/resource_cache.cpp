#include "memory/resource_cache.hpp"
#include <new>
namespace LowMemory {
namespace {
const ResourceCache* registry[16]{};
}
const ResourceCache* ResourceCache::registered(std::size_t i) noexcept {
    return i < 16 ? registry[i] : nullptr;
}
Tag ResourceCache::tag(ResourceKind k) noexcept {
    switch (k) {
    case ResourceKind::Mesh:
        return Tag::Meshes;
    case ResourceKind::Texture:
        return Tag::Textures;
    case ResourceKind::Material:
        return Tag::Materials;
    case ResourceKind::Shader:
        return Tag::Shaders;
    }
    return Tag::Core;
}
ResourceCache::ResourceCache(
    Budget& b, Arena& a, std::uint32_t n, Loader l, Destroy d, void* c) noexcept
    : budget_(b), scratch_(a), context_(c), load_(l), destroy_(d) {
    if (!n || n > 65536 || !l || !d) {
        return;
    }
    slots_ =
        static_cast<Slot*>(allocate(b, Tag::Core, sizeof(Slot) * n, alignof(std::max_align_t)));
    if (!slots_) {
        return;
    }
    capacity_ = n;
    for (std::uint32_t i = 0; i < n; ++i) {
        new (slots_ + i) Slot{};
    }
    for (auto& entry : registry) {
        if (!entry) {
            entry = this;
            break;
        }
    }
}
ResourceCache::~ResourceCache() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& entry : registry) {
        if (entry == this) {
            entry = nullptr;
        }
    }
    for (std::uint32_t i = 0; i < capacity_; ++i) {
#ifdef LEGACY_MEMORY_DEBUG
        if (slots_[i].refs && budget_.logger) {
            budget_.logger("cache.leaked-reference", tag(slots_[i].key.kind), slots_[i].refs);
        }
#endif
        dispose(i);
    }
    deallocate(budget_, Tag::Core, slots_, sizeof(Slot) * capacity_, alignof(std::max_align_t));
}
bool ResourceCache::valid(Handle h) const noexcept {
    if (!h || h.index() >= capacity_) {
        return false;
    }
    auto& s = slots_[h.index()];
    return s.generation == h.generation() && s.state != State::Free && s.state != State::Retired;
}
void ResourceCache::dispose(std::uint32_t i) noexcept {
    auto& s = slots_[i];
    if (s.state == State::Free || s.state == State::Retired) {
        return;
    }
    const auto gpuBytes = s.payload.gpuBytes;
    if (s.state == State::Ready || s.state == State::Loading) {
        destroy_(context_, s.key, s.payload);
    }
    budget_.release(tag(s.key.kind), s.reservation);
    if (s.state == State::Ready) {
        --stats_.live;
        stats_.gpuBytes -= gpuBytes;
    }
    if (s.state == State::Queued || s.state == State::Loading) {
        --stats_.queued;
    }
    auto generation = s.generation;
    s = Slot{};
    if (generation == UINT16_MAX) {
        s.generation = generation;
        s.state = State::Retired;
    } else {
        s.generation = generation + 1;
    }
}
Handle ResourceCache::request(ResourceKey key, std::size_t bytes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<unsigned>(key.kind) > static_cast<unsigned>(ResourceKind::Shader)) {
        return {};
    }
    for (std::uint32_t i = 0; i < capacity_; ++i) {
        auto& s = slots_[i];
        if (s.state != State::Free && s.state != State::Retired && s.key.id == key.id &&
            s.key.kind == key.kind) {
            if (s.refs == UINT32_MAX || s.state == State::Failed) {
                return {};
            }
            ++s.refs;
            s.touched = ++clock_;
            ++stats_.hits;
            return Handle::make(std::uint16_t(i), s.generation);
        }
    }
    ++stats_.misses;
    // Eviction itself is performed only in pump(), never synchronously in request.
    if (!budget_.fits(tag(key.kind), bytes)) {
        if (budget_.logger) {
            budget_.logger("cache.admission-deferred", tag(key.kind), bytes);
        }
        return {};
    }
    for (std::uint32_t i = 0; i < capacity_; ++i) {
        auto& s = slots_[i];
        if (s.state == State::Free) {
            if (!budget_.acquire(tag(key.kind), bytes)) {
                return {};
            }
            s.key = key;
            s.refs = 1;
            s.reservation = bytes;
            s.touched = ++clock_;
            s.state = State::Queued;
            ++stats_.queued;
            return Handle::make(std::uint16_t(i), s.generation);
        }
    }
    return {};
}
Handle ResourceCache::adopt(ResourceKey key, Payload payload, std::size_t bytes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (payload.cpuBytes > bytes || payload.gpuBytes > SIZE_MAX - stats_.gpuBytes ||
        static_cast<unsigned>(key.kind) > static_cast<unsigned>(ResourceKind::Shader)) {
        return {};
    }
    for (std::uint32_t i = 0; i < capacity_; ++i) {
        auto& s = slots_[i];
        if (s.state != State::Free && s.state != State::Retired && s.key.id == key.id &&
            s.key.kind == key.kind) {
            return {};
        }
    }
    for (std::uint32_t i = 0; i < capacity_; ++i) {
        auto& s = slots_[i];
        if (s.state != State::Free) {
            continue;
        }
        if (!budget_.acquire(tag(key.kind), bytes)) {
            return {};
        }
        s.key = key;
        s.refs = 1;
        s.reservation = bytes;
        s.touched = ++clock_;
        s.state = State::Ready;
        s.payload = payload;
        ++stats_.live;
        stats_.gpuBytes += payload.gpuBytes;
        return Handle::make(std::uint16_t(i), s.generation);
    }
    return {};
}
Handle ResourceCache::findPayload(ResourceKind kind,
                                  std::uintptr_t object,
                                  std::uint32_t mask,
                                  std::uint32_t value) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    for (std::uint32_t i = 0; i < capacity_; ++i) {
        auto& s = slots_[i];
        if (s.state == State::Ready && s.key.kind == kind && s.payload.object == object &&
            (s.key.id & mask) == value) {
            s.touched = ++clock_;
            ++stats_.hits;
            return Handle::make(std::uint16_t(i), s.generation);
        }
    }
    ++stats_.misses;
    return {};
}
bool ResourceCache::reportGpuBytes(Handle h, std::size_t bytes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!valid(h)) {
        return false;
    }
    auto& s = slots_[h.index()];
    if (s.state != State::Ready || !s.refs) {
        return false;
    }
    const auto without = stats_.gpuBytes - s.payload.gpuBytes;
    if (bytes > SIZE_MAX - without) {
        return false;
    }
    s.payload.gpuBytes = bytes;
    stats_.gpuBytes = without + bytes;
    return true;
}
std::uint32_t ResourceCache::references(Handle h) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return valid(h) ? slots_[h.index()].refs : 0;
}
bool ResourceCache::retain(Handle h) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!valid(h)) {
        return false;
    }
    auto& s = slots_[h.index()];
    if (s.refs == UINT32_MAX) {
        return false;
    }
    ++s.refs;
    s.touched = ++clock_;
    return true;
}
bool ResourceCache::release(Handle h) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!valid(h) || !slots_[h.index()].refs) {
        return false;
    }
    --slots_[h.index()].refs;
    return true;
}
const Payload* ResourceCache::get(Handle h) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!valid(h)) {
        return nullptr;
    }
    auto& s = slots_[h.index()];
    if (!s.refs || s.state != State::Ready) {
        return nullptr;
    }
    s.touched = ++clock_;
    return &s.payload;
}
void ResourceCache::pump(std::uint32_t operations) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    while (operations--) {
        std::uint32_t oldest = UINT32_MAX;
        for (std::uint32_t i = 0; i < capacity_; ++i) {
            auto& s = slots_[i];
            if (!s.refs && s.state != State::Free && s.state != State::Retired &&
                (oldest == UINT32_MAX || s.touched < slots_[oldest].touched)) {
                oldest = i;
            }
        }
        if (oldest != UINT32_MAX) {
            if (budget_.logger) {
                budget_.logger("cache.evict-unreferenced",
                               tag(slots_[oldest].key.kind),
                               slots_[oldest].reservation);
            }
            dispose(oldest);
            continue;
        }
        std::uint32_t work = UINT32_MAX;
        for (std::uint32_t i = 0; i < capacity_; ++i) {
            if (slots_[i].state == State::Queued || slots_[i].state == State::Loading) {
                if (work == UINT32_MAX || slots_[i].touched < slots_[work].touched) {
                    work = i;
                }
            }
        }
        if (work == UINT32_MAX) {
            break;
        }
        auto& s = slots_[work];
        s.state = State::Loading;
        scratch_.reset();
        auto result = load_(context_, s.key, s.payload, scratch_);
        scratch_.reset();
        s.touched = ++clock_;
        if (result == LoadResult::Pending) {
            continue;
        }
        if (result == LoadResult::Failed || s.payload.cpuBytes > s.reservation) {
            destroy_(context_, s.key, s.payload);
            s.payload = {};
            s.state = State::Failed;
            --stats_.queued;
            continue;
        }
        s.state = State::Ready;
        --stats_.queued;
        ++stats_.live;
        stats_.gpuBytes += s.payload.gpuBytes;
    }
}
} // namespace LowMemory
