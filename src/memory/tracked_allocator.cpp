#include "memory/tracked_allocator.hpp"
#include "memory/model_allocation_scope.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
namespace LowMemory {
namespace {
struct alignas(std::max_align_t) OwnedHeader {
    void* base;
    std::size_t reserved, requested, alignment;
    Tag tag;
};
OwnedHeader* header(void* pointer) noexcept {
    return reinterpret_cast<OwnedHeader*>(static_cast<unsigned char*>(pointer) -
                                          sizeof(OwnedHeader));
}
} // namespace
void* ownedAllocate(Tag tag, std::size_t bytes, std::size_t alignment) noexcept {
    tag = allocationTag(tag);
    if (!alignment || (alignment & (alignment - 1))) {
        return nullptr;
    }
    alignment = std::max(alignment, alignof(OwnedHeader));
    if (!bytes) {
        bytes = 1;
    }
    if (alignment - 1 > SIZE_MAX - sizeof(OwnedHeader) ||
        bytes > SIZE_MAX - sizeof(OwnedHeader) - (alignment - 1)) {
        return nullptr;
    }
    const auto reserved = bytes + sizeof(OwnedHeader) + alignment - 1;
    auto* base = allocate(coreBudget(), tag, reserved, alignment);
    if (!base) {
        return nullptr;
    }
    void* result = static_cast<unsigned char*>(base) + sizeof(OwnedHeader);
    std::size_t space = reserved - sizeof(OwnedHeader);
    if (!std::align(alignment, bytes, result, space)) {
        deallocate(coreBudget(), tag, base, reserved, alignment);
        return nullptr;
    }
    new (header(result)) OwnedHeader{base, reserved, bytes, alignment, tag};
    return result;
}
void ownedFree(void* pointer) noexcept {
    if (!pointer) {
        return;
    }
    const auto h = *header(pointer);
    deallocate(coreBudget(), h.tag, h.base, h.reserved, h.alignment);
}
void* ownedReallocate(void* pointer, std::size_t bytes) noexcept {
    if (!pointer) {
        return nullptr; // initial allocation must name its tag/alignment
    }
    if (!bytes) {
        ownedFree(pointer);
        return nullptr;
    }
    const auto h = *header(pointer);
    auto* next = ownedAllocate(h.tag, bytes, h.alignment);
    if (!next) {
        return nullptr;
    }
    std::memcpy(next, pointer, std::min(bytes, h.requested));
    ownedFree(pointer);
    return next;
}
void* trackedReallocate(Tag tag,
                        void* pointer,
                        std::size_t oldBytes,
                        std::size_t newBytes) noexcept {
    auto& budget = coreBudget();
    if (!pointer) {
        oldBytes = 0;
    }
    if (!newBytes) {
        const bool releasing = pointer != nullptr;
        std::free(pointer);
        if (releasing) {
            budget.release(tag, oldBytes);
        }
        return nullptr;
    }
    if (!budget.acquire(tag, newBytes)) {
        return nullptr;
    }
    const bool replacing = pointer != nullptr;
    auto* next = std::realloc(pointer, newBytes);
    if (!next) {
        budget.release(tag, newBytes);
        return nullptr;
    }
    if (replacing) {
        budget.release(tag, oldBytes);
    }
    return next;
}
void* trackedAllocate(Tag tag, std::size_t bytes, std::size_t alignment) {
    if (!bytes) {
        return nullptr;
    }
    auto* p = allocate(coreBudget(), tag, bytes, alignment);
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}
void trackedFree(Tag tag, void* p, std::size_t bytes, std::size_t alignment) noexcept {
    deallocate(coreBudget(), tag, p, bytes, alignment);
}
} // namespace LowMemory
