#include "memory/traversal_scratch.hpp"
#include <array>
#include <stdexcept>
namespace LowMemory {
namespace {
struct Scratch {
    std::array<TraversalSnapshot::Values, 8> slots;
    unsigned depth = 0;
    bool sealed = false;
};
Scratch& scratch() {
    thread_local Scratch value;
    return value;
}
} // namespace
void reserveTraversalScratch(std::size_t entities, unsigned nesting, bool seal) {
    auto& s = scratch();
    if (s.depth || s.sealed || entities > 65535 || nesting > s.slots.size()) {
        throw std::length_error("Invalid mutation traversal scratch reservation");
    }
    for (unsigned i = 0; i < nesting; ++i) {
        s.slots[i].reserve(entities);
    }
    s.sealed = seal;
}
void releaseTraversalScratch() {
    auto& s = scratch();
    if (s.depth) {
        throw std::logic_error("Mutation traversal snapshot is still in use");
    }
    for (auto& v : s.slots) {
        TraversalSnapshot::Values{}.swap(v);
    }
    s.sealed = false;
}
TraversalSnapshot::TraversalSnapshot(std::size_t count) {
    auto& s = scratch();
    if (s.depth == s.slots.size() || count > 65535) {
        throw std::length_error("Mutation traversal nesting/entity capacity exhausted");
    }
    auto& values = s.slots[s.depth];
    if (s.sealed && count > values.capacity()) {
        throw std::length_error("Sealed mutation traversal scratch exhausted");
    }
    values.clear();
    values.reserve(count); // may throw before depth changes
    values_ = &values;
    ++s.depth;
}
TraversalSnapshot::~TraversalSnapshot() {
    values_->clear();
    --scratch().depth;
}
} // namespace LowMemory
