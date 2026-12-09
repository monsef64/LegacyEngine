#pragma once
#include "editor/object_clipboard.hpp"
#include <map>
#include <set>

// One remap for the complete selected forest, including references between
// different roots. No UI globals; safe for either editor frontend.
namespace ObjectForests {
struct Result {
    std::vector<Entity> roots, selection;
    Entity primary{};
};
inline std::uint32_t key(Entity entity) {
    return std::uint32_t(entity.generation) << 16 | entity.index;
}
inline Result copy(World& source,
                   const std::vector<Entity>& requested,
                   Entity primary,
                   World& destination,
                   bool preserveParents = false,
                   bool renameRoots = true) {
    std::vector<Entity> selected;
    std::set<std::uint32_t> selectedKeys;
    for (auto entity : requested) {
        if (source.has<Transform>(entity) && !source.has<TerrainTreeMember>(entity) &&
            selectedKeys.insert(key(entity)).second) {
            selected.push_back(entity);
        }
    }
    if (selected.empty()) {
        return {};
    }
    std::vector<Entity> roots;
    for (auto entity : selected) {
        bool nested = false;
        std::set<std::uint32_t> visited;
        for (auto parent = getParent(source, entity); parent != Entity{};
             parent = getParent(source, parent)) {
            if (!visited.insert(key(parent)).second) {
                throw std::runtime_error("Cyclic source hierarchy");
            }
            if (selectedKeys.count(key(parent))) {
                nested = true;
                break;
            }
        }
        if (!nested) {
            roots.push_back(entity);
        }
    }
    if (roots.empty()) {
        throw std::runtime_error("Selection has no acyclic roots");
    }
    std::map<std::uint32_t, std::vector<Entity>> children;
    source.eachReadOnly<Parent>([&](Entity entity, const Parent& parent) {
        if (!source.has<TerrainTreeMember>(entity)) {
            children[key(parent.entity)].push_back(entity);
        }
    });
    auto originals = roots;
    std::set<std::uint32_t> rootKeys, included;
    for (auto root : roots) {
        rootKeys.insert(key(root));
    }
    for (std::size_t i = 0; i < originals.size(); ++i) {
        if (!included.insert(key(originals[i])).second) {
            throw std::runtime_error("Cyclic source hierarchy");
        }
        const auto found = children.find(key(originals[i]));
        if (found != children.end()) {
            originals.insert(originals.end(), found->second.begin(), found->second.end());
        }
    }
    if (originals.size() > ProjectIO::maxObjects ||
        destination.entities().size() > ProjectIO::maxObjects - originals.size()) {
        throw std::runtime_error("Copied forest exceeds scene object limit");
    }
    auto before = destination.snapshot();
    try {
        std::map<std::uint32_t, Entity> copies;
        for (auto entity : originals) {
            const auto copy = copyLevelObject(source, entity, destination);
            copies.emplace(key(entity), copy);
            destination.remove<PrefabMember>(copy);
            destination.remove<PrefabInstance>(copy);
            if (!renameRoots || !rootKeys.count(key(entity))) {
                if (const auto* name = source.tryGet<ObjectName>(entity)) {
                    const auto value = *name;
                    destination.add(copy, value);
                }
            }
        }
        auto remap = [&](Entity entity) {
            const auto found = copies.find(key(entity));
            return found != copies.end()     ? found->second
                   : &source == &destination ? entity
                                             : Entity{};
        };
        for (auto original : originals) {
            const auto entity = copies.at(key(original));
            if (!rootKeys.count(key(original)) || preserveParents) {
                const auto parent = remap(getParent(source, original));
                if (!setParent(destination, entity, parent)) {
                    throw std::runtime_error("Cannot parent copied forest");
                }
            }
            if (auto* scripts = destination.tryGet<LuauScript>(entity)) {
                for (auto* attachment : scriptSlots(*scripts)) {
                    for (auto& [name, field] : attachment->fields) {
                        if (auto* reference = std::get_if<ScriptReference>(&field)) {
                            reference->entity = remap(reference->entity);
                        }
                    }
                }
            }
            if (auto* camera = destination.tryGet<Camera>(entity)) {
                camera->targetEntity = remap(camera->targetEntity);
            }
            if (auto* camera = destination.tryGet<TPSCamera>(entity)) {
                camera->target = remap(camera->target);
                camera->initialized = false;
                camera->resolvedDistance = 0;
            }
            if (auto* bone = destination.tryGet<BoneAttachment>(entity)) {
                bone->source = remap(bone->source);
            }
            if (auto* timer = destination.tryGet<Timer>(entity)) {
                timer->elapsed = 0;
                timer->running = timer->paused = timer->initialized = false;
            }
        }
        updateHierarchy(destination);
        Result result;
        for (auto root : roots) {
            result.roots.push_back(copies.at(key(root)));
        }
        for (auto entity : selected) {
            result.selection.push_back(copies.at(key(entity)));
        }
        const auto found = copies.find(key(primary));
        result.primary = found == copies.end() ? result.selection.front() : found->second;
        return result;
    } catch (...) {
        destination.adopt(std::move(*before));
        throw;
    }
}

class Clipboard {
    std::unique_ptr<World> data_;
    Result saved_;

  public:
    bool available() const {
        return data_ && !saved_.roots.empty();
    }
    void clear() {
        data_.reset();
        saved_ = {};
    }
    void copy(World& world, const std::vector<Entity>& selection, Entity primary) {
        auto data = std::make_unique<World>();
        auto saved = ObjectForests::copy(world, selection, primary, *data, false, false);
        if (saved.roots.empty()) {
            return;
        }
        data_ = std::move(data);
        saved_ = std::move(saved);
    }
    Result paste(World& world) {
        return available() ? ObjectForests::copy(*data_, saved_.selection, saved_.primary, world)
                           : Result{};
    }
};
} // namespace ObjectForests
