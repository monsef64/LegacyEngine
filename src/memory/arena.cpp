#include "memory/arena.hpp"
#include <cstring>
#include <memory>
namespace LowMemory {
Arena::Arena(Budget& b, Tag t, std::size_t n) noexcept : budget_(b), tag_(t) {
    data_ = allocate(b, t, n, 64);
    if (data_) {
        capacity_ = n;
    }
}
Arena::~Arena() {
    release();
}
void Arena::release() noexcept {
    deallocate(budget_, tag_, data_, capacity_, 64);
    data_ = nullptr;
    capacity_ = used_ = 0;
}
void* Arena::take(std::size_t n, std::size_t alignment) noexcept {
    if (!data_ || !n || !alignment || (alignment & (alignment - 1))) {
        return nullptr;
    }
    auto* p = static_cast<unsigned char*>(data_) + used_;
    std::size_t space = capacity_ - used_;
    void* result = p;
    if (!std::align(alignment, n, result, space)) {
        return nullptr;
    }
    used_ = capacity_ - space + n;
    if (used_ > peak_) {
        peak_ = used_;
    }
    return result;
}
void Arena::reset() noexcept {
#ifdef LEGACY_MEMORY_DEBUG
    if (data_) {
        std::memset(data_, 0xdd, used_);
    }
#endif
    used_ = 0;
}
} // namespace LowMemory
