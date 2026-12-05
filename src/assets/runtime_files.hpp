#pragma once
#include <array>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

// Immutable exported-project backing store. AssetManager copies share ownership
// so decode jobs keep package keys and private native files alive. The bounded
// weak registry bridges legacy subsystems that only receive an asset-root path.
class RuntimeFiles {
    struct Slot {
        std::filesystem::path root;
        const RuntimeFiles* identity = nullptr;
        std::weak_ptr<const RuntimeFiles> owner;
    };
    struct Registry {
        std::mutex mutex;
        std::array<Slot, 16> slots;
    };
    static Registry& registry() {
        static Registry instance;
        return instance;
    }

  public:
    virtual ~RuntimeFiles() {
        auto& state = registry();
        std::lock_guard<std::mutex> lock(state.mutex);
        for (auto& slot : state.slots) {
            if (slot.identity == this) {
                slot.owner.reset();
                slot.identity = nullptr;
                slot.root.clear();
            }
        }
    }
    virtual const std::vector<std::string>& inventory() const = 0;
    virtual bool owns(const std::filesystem::path& root) const = 0;
    virtual void materialize(const std::string& asset) const = 0;
    static void attach(const std::filesystem::path& root,
                       const std::shared_ptr<const RuntimeFiles>& owner) {
        auto& state = registry();
        std::lock_guard<std::mutex> lock(state.mutex);
        for (auto& slot : state.slots) {
            if (!slot.identity) {
                slot.root = root;
                slot.owner = owner;
                slot.identity = owner.get();
                return;
            }
        }
        throw std::runtime_error("Too many active runtime packages");
    }
    static std::shared_ptr<const RuntimeFiles> find(const std::filesystem::path& root) {
        auto& state = registry();
        std::lock_guard<std::mutex> lock(state.mutex);
        for (const auto& slot : state.slots) {
            if (slot.identity && slot.root == root) {
                return slot.owner.lock();
            }
        }
        return {};
    }
};
