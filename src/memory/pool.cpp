#include "memory/pool.hpp"
#include <cassert>
#include <cstring>
#include <limits>
namespace LowMemory {
Pool::Pool(Budget& b, Tag t, std::uint32_t n, std::size_t size, std::size_t align) noexcept
    : budget_(b), tag_(t) {
    if (!n || n > 65536 || !size || !align || (align & (align - 1)) ||
        size > SIZE_MAX - (align - 1)) {
        return;
    }
    alignment_ = align < alignof(std::max_align_t) ? alignof(std::max_align_t) : align;
    // Backing allocation may be max-aligned, but each element needs only T's
    // own alignment. Do not round a 4-byte particle attribute up to 16 bytes.
    stride_ = (size + align - 1) & ~(align - 1);
    if (stride_ > SIZE_MAX / n) {
        return;
    }
    bytes_ = stride_ * n;
    metadata_ = sizeof(Slot) * n;
    data_ = allocate(b, t, bytes_, alignment_);
    if (!data_) {
        return;
    }
    slots_ = static_cast<Slot*>(allocate(b, t, metadata_, alignof(std::max_align_t)));
    if (!slots_) {
        deallocate(b, t, data_, bytes_, alignment_);
        data_ = nullptr;
        return;
    }
    capacity_ = n;
    free_ = 0;
    for (std::uint32_t i = 0; i < n; ++i) {
        new (slots_ + i) Slot{i + 1 < n ? i + 1 : UINT32_MAX, 1, false};
    }
}
Pool::~Pool() {
#ifdef LEGACY_MEMORY_DEBUG
    if (live_ && budget_.logger) {
        budget_.logger("pool.live-objects-at-shutdown", tag_, live_);
    }
#endif
    deallocate(budget_, tag_, slots_, metadata_, alignof(std::max_align_t));
    deallocate(budget_, tag_, data_, bytes_, alignment_);
}
Handle Pool::liveAt(std::uint32_t i) const noexcept {
    return i < capacity_ && slots_[i].live ? Handle::make(std::uint16_t(i), slots_[i].generation)
                                           : Handle{};
}
Handle Pool::acquire() noexcept {
    if (free_ == UINT32_MAX) {
        return {};
    }
    auto i = free_;
    auto& s = slots_[i];
    free_ = s.next;
    s.live = true;
    ++live_;
#ifdef LEGACY_MEMORY_DEBUG
    std::memset(static_cast<unsigned char*>(data_) + stride_ * i, 0xcd, stride_);
#endif
    return Handle::make(std::uint16_t(i), s.generation);
}
void* Pool::get(Handle h) noexcept {
    if (!h || h.index() >= capacity_) {
        return nullptr;
    }
    auto& s = slots_[h.index()];
    return s.live && s.generation == h.generation()
               ? static_cast<unsigned char*>(data_) + stride_ * h.index()
               : nullptr;
}
bool Pool::release(Handle h) noexcept {
    auto* p = get(h);
    if (!p) {
        return false;
    }
#ifdef LEGACY_MEMORY_DEBUG
    std::memset(p, 0xdd, stride_);
#endif
    auto& s = slots_[h.index()];
    s.live = false;
    --live_;
    if (s.generation != UINT16_MAX) {
        ++s.generation;
        s.next = free_;
        free_ = h.index();
    }
    return true;
}
} // namespace LowMemory
