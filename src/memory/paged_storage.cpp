#include "memory/paged_storage.hpp"
namespace LowMemory {
void* componentPageAllocate(std::size_t bytes, std::size_t alignment) {
    return trackedAllocate(Tag::Entities, bytes, alignment);
}
void componentPageFree(void* p, std::size_t bytes, std::size_t alignment) noexcept {
    trackedFree(Tag::Entities, p, bytes, alignment);
}
} // namespace LowMemory
