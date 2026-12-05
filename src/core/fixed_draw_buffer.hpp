#pragma once
#include <array>
#include <cassert>
#include <cstddef>
#include <type_traits>

// Small bounded draw records only: no dynamic storage or owning payloads.
// push_back reports overflow without overwriting live records.
template <class T, std::size_t Capacity> class FixedDrawBuffer {
    static_assert(std::is_trivially_copyable<T>::value, "Draw records must be trivial");
    std::array<T, Capacity> values_{};
    std::size_t size_ = 0;

  public:
    bool push_back(T value) noexcept {
        if (size_ == Capacity) {
            return false;
        }
        values_[size_++] = value;
        return true;
    }
    void clear() noexcept {
        size_ = 0;
    }
    std::size_t size() const noexcept {
        return size_;
    }
    bool empty() const noexcept {
        return size_ == 0;
    }
    T* begin() noexcept {
        return values_.data();
    }
    T* end() noexcept {
        return values_.data() + size_;
    }
    const T* begin() const noexcept {
        return values_.data();
    }
    const T* end() const noexcept {
        return values_.data() + size_;
    }
    const T& operator[](std::size_t i) const noexcept {
        assert(i < size_);
        return values_[i];
    }
};
