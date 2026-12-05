#include "memory/traversal_scratch.hpp"
#include <atomic>
#include <stdexcept>
// A small entity-component system (ECS).
//
//   * An entity is an id. It has no data and no behaviour of its own.
//   * A component is a plain struct of data that is attached to an entity, such
//     as its Transform (see components.hpp). Any struct can be a component;
//     nothing has to be registered.
//   * A system is code that visits every entity having certain components. The
//     renderer, for example, draws every entity with a Transform and a
//     MeshRenderer.
//
// The World holds all of them:
//
//     World world;
//
//     Entity crate = world.create();
//     world.add(crate, Transform{{0.0f, 1.0f, 0.0f}});
//     world.add(crate, MeshRenderer{cubeMesh, {0.9f, 0.5f, 0.1f}});
//
//     world.get<Transform>(crate).position.y += 1.0f;
//
//     world.each<Transform, MeshRenderer>(
//         [](Entity entity, Transform& transform, MeshRenderer& renderer) {
//             // called once for every entity that has both components
//         });
//
//     world.destroy(crate);

#pragma once

#include "memory/paged_storage.hpp"
#include "memory/root_allocator.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

// Identifies one entity of a World. Copy it around freely. Once the entity is
// destroyed its id is dead for good: World::alive() returns false for it, even
// after the World has reused the slot for a new entity.
struct Entity {
    std::uint16_t index;
    std::uint16_t generation;
    // Keep source-level {index,generation} construction while storing one 32-bit
    // identity. Out-of-range legacy input is invalid, never silently truncated.
    constexpr Entity(std::uint32_t i = UINT32_MAX, std::uint32_t g = 0) noexcept
        : index(i < UINT16_MAX && g <= UINT16_MAX ? std::uint16_t(i) : UINT16_MAX),
          generation(g <= UINT16_MAX ? std::uint16_t(g) : 0) {}
};
static_assert(sizeof(Entity) == 4, "Entity identity must remain 32 bits");

inline bool operator==(Entity a, Entity b) {
    return a.index == b.index && a.generation == b.generation;
}
inline bool operator!=(Entity a, Entity b) {
    return !(a == b);
}

class World {
    struct PoolBase;
    using PoolList = std::vector<
        std::unique_ptr<PoolBase>,
        LowMemory::TrackedAllocator<std::unique_ptr<PoolBase>, LowMemory::Tag::Entities>>;

  public:
    // Allocated pools plus opt-in owned payloads (e.g. particle SoA storage).
    // Other component-owned heap payloads still require their own instrumentation.
    std::size_t storageBytes() const {
        std::size_t bytes = sizeof(*this) + generations_.capacity() * sizeof(std::uint16_t) +
                            freeSlots_.capacity() * sizeof(std::uint16_t) +
                            (occupied_.capacity() + 7) / 8 +
                            pools_.capacity() * sizeof(std::unique_ptr<PoolBase>);
        for (const auto& pool : pools_) {
            if (pool) {
                bytes += pool->storageBytes();
            }
        }
        return bytes;
    }
    explicit World(std::size_t rootLimit = 24 * 1024 * 1024)
        : levelRoot_(LowMemory::makeLevelRoot(rootLimit)),
          occupied_(LowMemory::RootAllocator<bool>(levelRoot_)),
          generations_(LowMemory::RootAllocator<std::uint16_t>(levelRoot_)),
          freeSlots_(LowMemory::RootAllocator<std::uint16_t>(levelRoot_)) {}
    const LowMemory::LevelRoot& levelMemory() const noexcept {
        return *levelRoot_;
    }
    void levelLoaded() noexcept {
        levelRoot_->loaded();
    }
    // Destroys components/leases, then releases the old root's backing blocks.
    // Existing IDs and component references are invalid after explicit unload.
    void unload() {
        World empty(levelRoot_->limit());
        adopt(std::move(empty));
    }

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // Transfer a fully staged load without cloning every component a second time.
    // Unlike restore(), the source is consumed. Existing references are invalidated.
    void adopt(World&& source) noexcept {
        if (&source == this) {
            return;
        }
        componentPoolsSealed_ = source.componentPoolsSealed_;
        entityStorageSealed_ = source.entityStorageSealed_;
        entityLimit_ = source.entityLimit_;
        source.entityStorageSealed_ = false;
        source.entityLimit_ = 65535;
        source.componentPoolsSealed_ = false;
        occupied_ = std::move(source.occupied_);
        generations_ = std::move(source.generations_);
        freeSlots_ = std::move(source.freeSlots_);
        pools_ = std::move(source.pools_);
        levelRoot_.swap(source.levelRoot_);
    }

    // Explicit deep snapshots include every registered component pool and IDs.
    std::unique_ptr<World> snapshot() const {
        auto result = std::make_unique<World>();
        result->restore(*this);
        return result;
    }
    void restore(const World& source) {
        if (&source == this) {
            return;
        }
        World staged(source.levelRoot_->limit());
        for (const auto& pool : source.pools_) {
            staged.pools_.push_back(pool ? pool->clone(staged.levelRoot_) : nullptr);
        }
        staged.componentPoolsSealed_ = source.componentPoolsSealed_;
        staged.entityStorageSealed_ = source.entityStorageSealed_;
        staged.entityLimit_ = source.entityLimit_;
        staged.occupied_ = source.occupied_;
        staged.generations_ = source.generations_;
        staged.freeSlots_ = source.freeSlots_;
        if (staged.entityStorageSealed_) {
            staged.reserveEntityArrays(staged.entityLimit_);
        }
        staged.levelLoaded();
        adopt(std::move(staged)); // all allocation/copy failures leave *this untouched
    }

    // Value-only sparse snapshots for editor history. Allocator metadata is
    // retained so deletion/slot reuse restore the original IDs and generations.
    std::unique_ptr<World> snapshotEntities(const std::vector<std::uint32_t>& indices) const {
        auto result = std::make_unique<World>(levelRoot_->limit());
        result->componentPoolsSealed_ = componentPoolsSealed_;
        result->entityStorageSealed_ = entityStorageSealed_;
        result->entityLimit_ = entityLimit_;
        result->occupied_ = occupied_;
        result->generations_ = generations_;
        result->freeSlots_ = freeSlots_;
        result->pools_.resize(pools_.size());
        for (std::size_t i = 0; i < pools_.size(); ++i) {
            if (pools_[i]) {
                for (auto index : indices) {
                    pools_[i]->copyTo(index, index, result->pools_[i], result->levelRoot_);
                }
            }
        }
        return result;
    }
    void applyEntityDelta(const World& source, const std::vector<std::uint32_t>& indices) {
        if (this == &source) {
            return;
        }
        // Undo/delta restoration is an explicit allocation-capable operation,
        // not a simulation mutation. Reapply the checkpoint's seal after restore.
        struct RestoreSeal {
            World& world;
            bool previous;
            bool complete = false;
            ~RestoreSeal() {
                if (!complete && previous) {
                    world.sealComponentPools();
                }
            }
        } restoreSeal{*this, componentPoolsSealed_};
        unsealComponentPools();
        for (auto& pool : pools_) {
            if (pool) {
                for (auto index : indices) {
                    pool->remove(index);
                }
            }
        }
        if (pools_.size() < source.pools_.size()) {
            pools_.resize(source.pools_.size());
        }
        for (std::size_t i = 0; i < source.pools_.size(); ++i) {
            if (source.pools_[i]) {
                for (auto index : indices) {
                    source.pools_[i]->copyTo(index, index, pools_[i], levelRoot_);
                }
            }
        }
        componentPoolsSealed_ = source.componentPoolsSealed_;
        entityStorageSealed_ = source.entityStorageSealed_;
        entityLimit_ = source.entityLimit_;
        occupied_ = source.occupied_;
        generations_ = source.generations_;
        freeSlots_ = source.freeSlots_;
        if (entityStorageSealed_) {
            reserveEntityArrays(entityLimit_);
        }
        for (auto& p : pools_) {
            if (p) {
                p->sealed = componentPoolsSealed_;
            }
        }
        restoreSeal.complete = true;
    }

    // High-water slot range, including dead slots; useful for bounded indexed
    // traversal marks. Does not create an entity snapshot or allocate.
    std::size_t entitySlotCount() const noexcept {
        return generations_.size();
    }

    std::vector<Entity> entities() const {
        std::vector<Entity> result;
        for (std::size_t i = 0; i < generations_.size(); ++i) {
            if (occupied_[i]) {
                result.push_back({static_cast<std::uint32_t>(i), generations_[i]});
            }
        }
        return result;
    }

    // --- Entities -----------------------------------------------------------

    Entity create() {
        if (!freeSlots_.empty()) {
            const std::uint32_t index = freeSlots_.back();
            freeSlots_.pop_back();
            occupied_[index] = true;
            return {index, generations_[index]};
        }
        if (entityStorageSealed_ && generations_.size() >= entityLimit_) {
            throw std::runtime_error("Sealed entity capacity exhausted");
        }
        if (generations_.size() >= UINT16_MAX) {
            throw std::runtime_error("World exceeds 65535 entity slots (including retired slots)");
        }
        // Reserve both arrays before publishing an identity (exception safe).
        occupied_.reserve(generations_.size() + 1);
        generations_.push_back(0);
        occupied_.push_back(true);
        return {static_cast<std::uint32_t>(generations_.size() - 1), 0};
    }

    // Destroys the entity together with all its components. Does nothing if it
    // is already destroyed.
    void destroy(Entity entity) {
        if (!alive(entity)) {
            return;
        }
        for (const std::unique_ptr<PoolBase>& pool : pools_) {
            if (pool) {
                pool->remove(entity.index);
            }
        }
        occupied_[entity.index] = false;
        // A slot never wraps its generation and revives an old handle.
        if (generations_[entity.index] != UINT16_MAX) {
            ++generations_[entity.index];
            freeSlots_.push_back(entity.index);
        }
    }

    bool alive(Entity entity) const {
        return entity.index < generations_.size() && occupied_[entity.index] &&
               generations_[entity.index] == entity.generation;
    }

    // Copy component values without coupling runtime prefab cloning to editor UI code.
    void copyEntityFrom(const World& source, Entity original, Entity destination) {
        if (!source.alive(original) || !alive(destination)) {
            throw std::runtime_error("Cannot copy stale entity");
        }
        if (&source == this && original == destination) {
            return;
        }
        if (componentPoolsSealed_) {
            for (std::size_t i = 0; i < source.pools_.size(); ++i) {
                if (source.pools_[i] && source.pools_[i]->contains(original.index)) {
                    if (i >= pools_.size() || !pools_[i]) {
                        throw std::runtime_error("Component type was not reserved before sealing");
                    }
                    pools_[i]->checkSlot(destination.index);
                }
            }
        }
        for (auto& p : pools_) {
            if (p) {
                p->remove(destination.index);
            }
        }
        if (!componentPoolsSealed_ && pools_.size() < source.pools_.size()) {
            pools_.resize(source.pools_.size());
        }
        for (std::size_t i = 0; i < source.pools_.size(); ++i) {
            if (source.pools_[i] && source.pools_[i]->contains(original.index)) {
                source.pools_[i]->copyTo(original.index, destination.index, pools_[i], levelRoot_);
            }
        }
    }

    void reserveEntities(std::size_t limit) {
        if (entityStorageSealed_) {
            throw std::runtime_error("Unseal entities before reserving");
        }
        if (limit > 65535 || limit < generations_.size()) {
            throw std::length_error("Invalid entity reservation");
        }
        reserveEntityArrays(limit);
        entityLimit_ = static_cast<std::uint32_t>(limit);
    }
    // Setup-only headroom for all decoded component types. No invented component
    // registration and no sealing by default: gameplay may still add new types.
    void reserveExistingStorage(std::size_t extraEntities = 256, std::size_t extraComponents = 64) {
        if (entityStorageSealed_ || componentPoolsSealed_) {
            throw std::logic_error("Unseal World before preparing level headroom");
        }
        const auto limit =
            generations_.size() + std::min<std::size_t>(extraEntities, 65535 - generations_.size());
        reserveEntities(limit);
        for (auto& p : pools_) {
            if (p) {
                p->reserveHeadroom(extraComponents, limit);
            }
        }
    }
    void sealEntityStorage(std::size_t limit) {
        reserveEntities(limit);
        entityStorageSealed_ = true;
    }
    void unsealEntityStorage() noexcept {
        entityStorageSealed_ = false;
        entityLimit_ = 65535;
    }
    bool entityStorageSealed() const noexcept {
        return entityStorageSealed_;
    }
    void sealStorage(std::size_t entities) {
        sealEntityStorage(entities);
        sealComponentPools();
    }
    void unsealStorage() noexcept {
        unsealEntityStorage();
        unsealComponentPools();
    }

    // Explicit level/setup reservation. Only existing component pools may be
    // used after sealing; bounded pools refuse growth instead of using the heap.
    // Entity metadata and component-owned strings/particle buffers are separate.
    template <class T> void reserveComponents(std::size_t count, std::size_t entitySlots) {
        if (componentPoolsSealed_) {
            throw std::runtime_error("Unseal pools before reserving");
        }
        pool<T>().reserveStorage(count, entitySlots);
    }
    void sealComponentPools() noexcept {
        componentPoolsSealed_ = true;
        for (auto& p : pools_) {
            if (p) {
                p->sealed = true;
            }
        }
    }
    void unsealComponentPools() noexcept {
        componentPoolsSealed_ = false;
        for (auto& p : pools_) {
            if (p) {
                p->sealed = false;
            }
        }
    }
    bool componentPoolsSealed() const noexcept {
        return componentPoolsSealed_;
    }

    // --- Components ---------------------------------------------------------

    // Attaches a component to the entity, replacing the one of the same type if
    // it has one already:
    //
    //     world.add(entity, Transform{{0.0f, 1.0f, 0.0f}});
    //     world.add<RigidBody>(entity); // all default values
    template <typename T> T& add(Entity entity, T component = {}) {
        if (!alive(entity)) {
            fail<T>("add() was called for an entity that does not exist (any more)");
        }
        auto& destination = pool<T>();
        destination.admit(entity.index);
        prepareValue(component, 0);
        return destination.set(entity.index, std::move(component));
    }

    // Detaches the component. Does nothing if the entity does not have it.
    template <typename T> void remove(Entity entity) {
        if (alive(entity)) {
            if (auto* components = findPoolMutable<T>()) {
                components->remove(entity.index);
            }
        }
    }

    template <typename T> bool has(Entity entity) const {
        const Pool<T>* found = findPool<T>();
        return found && alive(entity) && found->has(entity.index);
    }

    // The entity's component, or nullptr if it does not have one.
    template <typename T> const T* tryGet(Entity entity) const {
        const Pool<T>* found = findPool<T>();
        return found && alive(entity) && found->has(entity.index) ? &found->get(entity.index)
                                                                  : nullptr;
    }
    template <typename T> T* tryGet(Entity entity) {
        auto* components = findPoolMutable<T>();
        return components && alive(entity) && components->has(entity.index)
                   ? &components->get(entity.index)
                   : nullptr;
    }

    // The entity's component. The entity must have it: use tryGet() or has()
    // when that is not certain.
    template <typename T> T& get(Entity entity) {
        T* component = tryGet<T>(entity);
        if (!component) {
            fail<T>(alive(entity)
                        ? "get() was called for an entity that does not have this component"
                        : "get() was called for an entity that does not exist (any more)");
        }
        return *component;
    }

    // --- Systems ------------------------------------------------------------

    // Calls fn(entity, component...) for every entity that has all the listed
    // components, in no particular order:
    //
    //     world.each<Transform, RigidBody>([](Entity entity, Transform& t, RigidBody& b) { ... });
    //
    // fn is free to create and destroy entities and to add and remove
    // components, on the entity it is visiting and on any other: an entity
    // that no longer has the components when its turn comes is skipped, and
    // the entities that fn creates are not visited by the same call. One rule
    // remains: the references handed to fn stop being valid as soon as fn adds
    // or removes a component of the same type on any entity.
    template <typename First, typename... Rest, typename Fn> void each(Fn&& fn) {
        // Adding and removing components moves the other components of the
        // pool around. So the entities are listed before the first call of
        // fn, and each one is looked up again when its turn comes.
        auto* initial = findPoolMutable<First>();
        if (!initial) {
            return;
        }
        LowMemory::TraversalSnapshot snapshot(initial->owners.size());
        auto& entities = snapshot.values();
        for (const std::uint32_t index : initial->owners) {
            entities.push_back(std::uint32_t(generations_[index]) << 16 | index);
        }
        for (const auto packed : entities) {
            const Entity entity{packed & 0xffffu, packed >> 16};
            if (!alive(entity)) {
                continue;
            }
            auto* first = findPoolMutable<First>();
            const std::tuple<Pool<Rest>*...> rest{findPoolMutable<Rest>()...};
            std::apply(
                [&](auto*... pools) {
                    if (first && (bool(pools) && ...)) {
                        if (first->has(entity.index) && (pools->has(entity.index) && ...)) {
                            fn(entity, first->get(entity.index), pools->get(entity.index)...);
                        }
                    }
                },
                rest);
        }
    }

    // Allocation-free mutable traversal. Component values may change, but callbacks
    // MUST NOT add/remove components/entities, restore or adopt this world.
    template <typename First, typename... Rest, typename Fn> void eachMutable(Fn&& fn) {
        auto* first = findPoolMutable<First>();
        if (!first) {
            return;
        }
        const std::tuple<Pool<Rest>*...> rest{findPoolMutable<Rest>()...};
        std::apply(
            [&](auto*... pools) {
                if ((bool(pools) && ...)) {
                    for (auto index : first->owners) {
                        if ((pools->has(index) && ...)) {
                            fn(Entity{index, generations_[index]},
                               first->get(index),
                               pools->get(index)...);
                        }
                    }
                }
            },
            rest);
    }

    // Allocation-free traversal for render/query systems. Components are const and
    // pools are looked up once. Unlike each(), callbacks MUST NOT create/destroy
    // entities, add/remove components, or restore this World through another alias.
    // Use each() whenever structural mutation is needed (e.g. script callbacks).
    template <typename First, typename... Rest, typename Fn> void eachReadOnly(Fn&& fn) const {
        const auto* first = findPool<First>();
        if (!first) {
            return;
        }
        const std::tuple<const Pool<Rest>*...> rest{findPool<Rest>()...};
        std::apply(
            [&](const auto*... pools) {
                if ((bool(pools) && ...)) {
                    for (const auto index : first->owners) {
                        if ((pools->has(index) && ...)) {
                            fn(Entity{index, generations_[index]},
                               first->get(index),
                               pools->get(index)...);
                        }
                    }
                }
            },
            rest);
    }

  private:
    // Optional component-owned fixed storage is prepared at attachment, not by
    // simulation traversal. Other component types have no initialization hook.
    template <class T>
    static auto prepareValue(T& value, int) -> decltype(value.prepareStorage(), void()) {
        value.prepareStorage();
    }
    template <class T> static void prepareValue(T&, long) {}
    template <class T>
    static auto ownedStorage(const T& value, int) -> decltype(value.runtimeStorageBytes()) {
        return value.runtimeStorageBytes();
    }
    template <class T> static std::size_t ownedStorage(const T&, long) {
        return 0;
    }
    // Dense logical component slots in reusable fixed-size pages. `slots`
    // maps an entity to its packed position (sparse set), with uint16 indices.
    struct PoolBase {
        static void* operator new(std::size_t n) {
            return LowMemory::trackedAllocate(
                LowMemory::Tag::Entities, n, alignof(std::max_align_t));
        }
        static void operator delete(void* p, std::size_t n) noexcept {
            LowMemory::trackedFree(LowMemory::Tag::Entities, p, n, alignof(std::max_align_t));
        }
        bool sealed = false;
        virtual ~PoolBase() = default;
        virtual std::size_t storageBytes() const = 0;
        virtual void reserveHeadroom(std::size_t extra, std::size_t entities) = 0;
        virtual void remove(std::uint32_t entityIndex) = 0;
        virtual bool contains(std::uint32_t entityIndex) const = 0;
        virtual void checkSlot(std::uint32_t entityIndex) const = 0;
        virtual std::unique_ptr<PoolBase>
        clone(const std::shared_ptr<LowMemory::LevelRoot>&) const = 0;
        virtual void copyTo(std::uint32_t source,
                            std::uint32_t destination,
                            std::unique_ptr<PoolBase>& target,
                            const std::shared_ptr<LowMemory::LevelRoot>& root) const = 0;
    };

    template <typename T> struct Pool final : PoolBase {
        static constexpr std::uint16_t kNone = UINT16_MAX;
        using Indices = std::vector<std::uint16_t, LowMemory::RootAllocator<std::uint16_t>>;
        Indices slots;  // entity index -> dense component position
        Indices owners; // entity index of each dense component
        LowMemory::PagedStorage<T> components;
        explicit Pool(std::shared_ptr<LowMemory::LevelRoot> root)
            : slots(LowMemory::RootAllocator<std::uint16_t>(root)),
              owners(LowMemory::RootAllocator<std::uint16_t>(root)), components(std::move(root)) {}
        Pool(const Pool& other, const std::shared_ptr<LowMemory::LevelRoot>& root)
            : PoolBase(other), slots(other.slots, LowMemory::RootAllocator<std::uint16_t>(root)),
              owners(other.owners, LowMemory::RootAllocator<std::uint16_t>(root)),
              components(other.components, root) {
            if (this->sealed) {
                reserveStorage(other.components.capacity(), other.slots.capacity());
            }
        }
        void reserveStorage(std::size_t count, std::size_t entities) {
            if (count > 65535 || entities > 65535) {
                throw std::length_error("Component reservation exceeds handle range");
            }
            components.reserve(count);
            owners.reserve(components.capacity());
            slots.reserve(entities);
        }
        bool contains(std::uint32_t i) const override {
            return has(i);
        }
        void checkSlot(std::uint32_t i) const override {
            admit(i);
        }
        void admit(std::uint32_t entityIndex) const {
            if (entityIndex >= 65535) {
                throw std::length_error("Invalid component entity index");
            }
            if (!has(entityIndex) && this->sealed &&
                (components.size() == components.capacity() || owners.size() == owners.capacity() ||
                 entityIndex >= slots.capacity())) {
                throw std::runtime_error("Sealed component pool capacity exhausted");
            }
        }

        void reserveHeadroom(std::size_t extra, std::size_t entities) override {
            reserveStorage(components.size() + std::min(extra, entities - components.size()),
                           entities);
        }
        std::size_t storageBytes() const override {
            std::size_t bytes = sizeof(*this) + slots.capacity() * sizeof(std::uint16_t) +
                                owners.capacity() * sizeof(std::uint16_t) +
                                components.storageBytes();
            for (const auto& value : components) {
                bytes += ownedStorage(value, 0);
            }
            return bytes;
        }
        std::unique_ptr<PoolBase>
        clone(const std::shared_ptr<LowMemory::LevelRoot>& root) const override {
            return std::make_unique<Pool<T>>(*this, root);
        }

        void copyTo(std::uint32_t source,
                    std::uint32_t destination,
                    std::unique_ptr<PoolBase>& target,
                    const std::shared_ptr<LowMemory::LevelRoot>& root) const override {
            if (!has(source)) {
                return;
            }
            T value = get(source);
            if (!target) {
                target = std::make_unique<Pool<T>>(root);
            }
            static_cast<Pool<T>*>(target.get())->set(destination, std::move(value));
        }

        bool has(std::uint32_t entityIndex) const {
            return entityIndex < slots.size() && slots[entityIndex] != kNone;
        }

        T& get(std::uint32_t entityIndex) {
            return components[slots[entityIndex]];
        }

        const T& get(std::uint32_t entityIndex) const {
            return components[slots[entityIndex]];
        }

        T& set(std::uint32_t entityIndex, T&& component) {
            if (has(entityIndex)) {
                return get(entityIndex) = std::move(component);
            }
            admit(entityIndex);
            if (!this->sealed) {
                reserveStorage(components.size() + 1,
                               entityIndex < slots.capacity()
                                   ? slots.capacity()
                                   : std::min<std::size_t>(
                                         65535,
                                         std::max<std::size_t>(
                                             entityIndex + 1,
                                             std::max<std::size_t>(64, slots.capacity() * 2))));
            }
            if (entityIndex >= slots.size()) {
                slots.resize(entityIndex + 1, kNone);
            }
            // Publish sparse ownership only after T construction succeeds.
            components.push_back(std::move(component));
            owners.push_back(static_cast<std::uint16_t>(entityIndex));
            slots[entityIndex] = static_cast<std::uint16_t>(components.size() - 1);
            return components.back();
        }

        void remove(std::uint32_t entityIndex) override {
            if (!has(entityIndex)) {
                return;
            }
            // Keep the arrays packed: the last component moves into the gap.
            const std::uint32_t slot = slots[entityIndex];
            const std::uint32_t last = owners.back();
            if (last != entityIndex) {
                components[slot] = std::move(components.back());
                owners[slot] = last;
                slots[last] = slot;
            }
            slots[entityIndex] = kNone;
            components.pop_back();
            owners.pop_back();
        }
    };

    // Every component type gets a number the first time it is used; that
    // number is the position of its pool in `pools_`.
    static std::size_t nextTypeId() {
        // Different private Worlds may first encounter distinct component types
        // concurrently during worker-side level/prefab decoding.
        static std::atomic<std::size_t> next{0};
        return next.fetch_add(1, std::memory_order_relaxed);
    }

    template <typename T> static std::size_t typeId() {
        static_assert(std::is_same_v<T, std::decay_t<T>>,
                      "write component types without const, & or *: each<Transform>, not "
                      "each<const Transform&>");
        static const std::size_t id = nextTypeId();
        return id;
    }

    template <typename T> Pool<T>& pool() {
        const std::size_t id = typeId<T>();
        if (componentPoolsSealed_ && (id >= pools_.size() || !pools_[id])) {
            throw std::runtime_error("Component type was not reserved before sealing");
        }
        if (id >= pools_.size()) {
            pools_.resize(id + 1);
        }
        if (!pools_[id]) {
            pools_[id] = std::make_unique<Pool<T>>(levelRoot_);
        }
        return static_cast<Pool<T>&>(*pools_[id]);
    }

    template <typename T> const Pool<T>* findPool() const {
        const std::size_t id = typeId<T>();
        return id < pools_.size() ? static_cast<const Pool<T>*>(pools_[id].get()) : nullptr;
    }

    template <typename T> Pool<T>* findPoolMutable() {
        const auto id = typeId<T>();
        return id < pools_.size() ? static_cast<Pool<T>*>(pools_[id].get()) : nullptr;
    }

    // Misuse stops the program with an explanation rather than corrupting memory.
    template <typename T> [[noreturn]] static void fail(const char* message) {
        // GCC and Clang spell the type as its length followed by its name
        // ("9Transform"): skip the digits.
        const char* type = typeid(T).name();
        while (*type >= '0' && *type <= '9') {
            ++type;
        }
        std::fprintf(stderr, "ECS error: %s (component type: %s)\n", message, type);
        std::abort();
    }

    void reserveEntityArrays(std::size_t n) {
        occupied_.reserve(n);
        generations_.reserve(n);
        freeSlots_.reserve(n);
    }
    std::uint32_t entityLimit_ = 65535;
    bool entityStorageSealed_ = false;
    bool componentPoolsSealed_ = false;
    std::shared_ptr<LowMemory::LevelRoot> levelRoot_;
    std::vector<bool, LowMemory::RootAllocator<bool>>
        occupied_; // distinguishes destroyed/retired slots even with current generation
    std::vector<std::uint16_t, LowMemory::RootAllocator<std::uint16_t>>
        generations_; // current generation of every slot
    std::vector<std::uint16_t, LowMemory::RootAllocator<std::uint16_t>>
        freeSlots_;  // slots of destroyed entities
    PoolList pools_; // indexed by typeId<T>()
};
