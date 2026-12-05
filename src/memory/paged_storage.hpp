#pragma once
#include "memory/level_root.hpp"
#include "memory/tracked_allocator.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>
namespace LowMemory {
void* componentPageAllocate(std::size_t bytes, std::size_t alignment);
void componentPageFree(void*, std::size_t bytes, std::size_t alignment) noexcept;
// Owns fixed 64-element pages of raw slots, constructed densely on demand.
// Growth is EXPLICIT via reserve(), never push_back(). Popping destroys T but
// retains its slot/page until owner destruction. Appending does not relocate T.
// Pointer tables are charged to Entities; World pages come from its Level root.
// Standalone pages without a root are charged to Entities. Component payloads
// (strings/vectors) retain their own ownership and may allocate independently.
template <class T> class PagedStorage {
    static constexpr std::size_t perPage = 64, maxElements = 65535;
    std::vector<T*, TrackedAllocator<T*, Tag::Entities>> pages_;
    std::size_t size_ = 0;
    std::shared_ptr<LevelRoot> root_;
    void freePage(T* p) noexcept {
        if (!root_) {
            componentPageFree(p, sizeof(T) * perPage, alignment);
        }
    }
    static constexpr std::size_t alignment = alignof(T) > 64 ? alignof(T) : 64;
    T* at(std::size_t i) noexcept {
        return pages_[i / perPage] + i % perPage;
    }
    const T* at(std::size_t i) const noexcept {
        return pages_[i / perPage] + i % perPage;
    }

  public:
    explicit PagedStorage(std::shared_ptr<LevelRoot> root = {}) : root_(std::move(root)) {}
    ~PagedStorage() {
        clear();
        for (auto* p : pages_) {
            freePage(p);
        }
    }
    PagedStorage(const PagedStorage& other) : PagedStorage(other, {}) {}
    PagedStorage(const PagedStorage& other, std::shared_ptr<LevelRoot> root)
        : root_(std::move(root)) {
        try {
            reserve(other.size_);
            for (const auto& value : other) {
                push_back(value);
            }
        } catch (...) {
            clear();
            for (auto* p : pages_) {
                freePage(p);
            }
            throw;
        }
    }
    PagedStorage& operator=(const PagedStorage& other) {
        if (this != &other) {
            PagedStorage copy(other);
            swap(copy);
        }
        return *this;
    }
    PagedStorage(PagedStorage&& other) noexcept {
        swap(other);
    }
    PagedStorage& operator=(PagedStorage&& other) noexcept {
        if (this != &other) {
            PagedStorage moved(std::move(other));
            swap(moved);
        }
        return *this;
    }
    void swap(PagedStorage& other) noexcept {
        pages_.swap(other.pages_);
        std::swap(size_, other.size_);
        root_.swap(other.root_);
    }
    void reserve(std::size_t count) {
        if (count > maxElements) {
            throw std::length_error("Component pool exceeds 65535 slots");
        }
        const auto wanted = (count + perPage - 1) / perPage;
        if (wanted <= pages_.size()) {
            return;
        }
        pages_.reserve(wanted);
        while (pages_.size() < wanted) {
            pages_.push_back(
                static_cast<T*>(root_ ? root_->take(sizeof(T) * perPage, alignment)
                                      : componentPageAllocate(sizeof(T) * perPage, alignment)));
        }
    }
    template <class V> void push_back(V&& value) {
        if (size_ == capacity()) {
            throw std::length_error("Component pool capacity exhausted; reserve before use");
        }
        new (at(size_)) T(std::forward<V>(value));
        ++size_;
    }
    void pop_back() noexcept {
        assert(size_);
        at(--size_)->~T();
#ifdef LEGACY_MEMORY_DEBUG
        std::memset(at(size_), 0xdd, sizeof(T));
#endif
    }
    void clear() noexcept {
        while (size_) {
            pop_back();
        }
    }
    std::size_t size() const noexcept {
        return size_;
    }
    std::size_t capacity() const noexcept {
        return std::min(maxElements, pages_.size() * perPage);
    }
    std::size_t storageBytes() const noexcept {
        return pages_.size() * sizeof(T) * perPage + pages_.capacity() * sizeof(T*);
    }
    T& operator[](std::size_t i) noexcept {
        assert(i < size_);
        return *at(i);
    }
    const T& operator[](std::size_t i) const noexcept {
        assert(i < size_);
        return *at(i);
    }
    T& back() noexcept {
        return (*this)[size_ - 1];
    }
    const T& back() const noexcept {
        return (*this)[size_ - 1];
    }
    template <bool isConst> class Iterator {
        using Owner = std::conditional_t<isConst, const PagedStorage, PagedStorage>;
        Owner* owner_ = nullptr;
        std::size_t index_ = 0;

      public:
        using iterator_category = std::forward_iterator_tag;
        using value_type = T;
        using difference_type = std::ptrdiff_t;
        using reference = std::conditional_t<isConst, const T&, T&>;
        using pointer = std::conditional_t<isConst, const T*, T*>;
        Iterator() = default;
        Iterator(Owner* owner, std::size_t index) : owner_(owner), index_(index) {}
        reference operator*() const {
            return (*owner_)[index_];
        }
        pointer operator->() const {
            return &(**this);
        }
        Iterator& operator++() {
            ++index_;
            return *this;
        }
        Iterator operator++(int) {
            auto copy = *this;
            ++*this;
            return copy;
        }
        bool operator==(Iterator other) const {
            return owner_ == other.owner_ && index_ == other.index_;
        }
        bool operator!=(Iterator other) const {
            return !(*this == other);
        }
    };
    Iterator<false> begin() noexcept {
        return {this, 0};
    }
    Iterator<false> end() noexcept {
        return {this, size_};
    }
    Iterator<true> begin() const noexcept {
        return {this, 0};
    }
    Iterator<true> end() const noexcept {
        return {this, size_};
    }
};
} // namespace LowMemory
