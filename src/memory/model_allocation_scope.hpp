#pragma once
#include "memory/budget.hpp"

namespace LowMemory {
// Model decoding/cooking must not inherit the shared document or staging RAM
// ceilings. Allocations remain measured in the accounting-only Meshes domain.
// Scope is thread-local; nested scopes restore their caller's classification.
// Escaping allocations must store their actual tag until eventual destruction.
inline thread_local bool modelAllocationActive = false;
class ModelAllocationScope {
    bool previous_;

  public:
    explicit ModelAllocationScope(bool active = true) noexcept : previous_(modelAllocationActive) {
        modelAllocationActive = previous_ || active;
    }
    ~ModelAllocationScope() {
        modelAllocationActive = previous_;
    }
    ModelAllocationScope(const ModelAllocationScope&) = delete;
    ModelAllocationScope& operator=(const ModelAllocationScope&) = delete;
};
inline Tag allocationTag(Tag tag) noexcept {
    return modelAllocationActive && (tag == Tag::Documents || tag == Tag::Staging) ? Tag::Meshes
                                                                                   : tag;
}
} // namespace LowMemory
