#pragma once
#include "memory/tracked_allocator.hpp"
#include <map>
#include <memory>
#include <string>
struct RuntimeModel;
// Immutable dependency set published on the main thread after decode. Component
// and Undo copies share it without copying skeletons/records or allocating.
struct ModelAssetOwnership {
    using Record = std::shared_ptr<const RuntimeModel>;
    using Node = std::pair<const std::string, Record>;
    std::map<std::string,
             Record,
             std::less<std::string>,
             LowMemory::TrackedAllocator<Node, LowMemory::Tag::Meshes>>
        records;
};
