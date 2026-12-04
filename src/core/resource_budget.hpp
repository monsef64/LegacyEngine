#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

// Main-thread resident-cache coordinator, not a process/driver allocation limit.
// Callbacks run synchronously on the owning thread (including OpenGL eviction).
// Decode jobs must never access this registry. Each client reports measured or
// conservative resident bytes; active resources are excluded by its trim callback.
namespace ResourceBudget {
struct Usage {
    std::size_t cpu = 0, gpu = 0;
};
struct Participant {
    std::string name;
    Usage usage;
    std::function<Usage()> trim;
    std::size_t touched = 0;
};
class Coordinator {
    std::map<const void*, Participant> participants_;
    std::size_t clock_ = 0;

  public:
    Usage limit{512ull * 1024 * 1024, 512ull * 1024 * 1024};
    Usage total() const {
        Usage usage;
        for (const auto& p : participants_) {
            usage.cpu += p.second.usage.cpu;
            usage.gpu += p.second.usage.gpu;
        }
        return usage;
    }
    void attach(const void* id, std::string name, std::function<Usage()> trim) {
        participants_.emplace(id, Participant{std::move(name), {}, std::move(trim), ++clock_});
    }
    void detach(const void* id) {
        participants_.erase(id);
    }
    void report(const void* id, Usage usage) {
        auto& p = participants_.at(id);
        p.usage = usage;
        p.touched = ++clock_;
    }
    // target is the requester's TOTAL post-admission usage, not an increment.
    // Its own cache must be trimmed before admission, so iterators/references
    // held by the requester cannot be invalidated by a reentrant trim.
    void admit(const void* id, Usage target) {
        if (target.cpu > limit.cpu || target.gpu > limit.gpu) {
            throw std::runtime_error("Resource request exceeds shared cache limit: " +
                                     participants_.at(id).name);
        }
        auto fits = [&] {
            auto all = total();
            const auto old = participants_.at(id).usage;
            return target.cpu <= limit.cpu && target.gpu <= limit.gpu &&
                   all.cpu - old.cpu <= limit.cpu - target.cpu &&
                   all.gpu - old.gpu <= limit.gpu - target.gpu;
        };
        std::set<const void*> pinned;
        while (!fits()) {
            auto oldest = participants_.end();
            for (auto it = participants_.begin(); it != participants_.end(); ++it) {
                if (it->first != id && !pinned.count(it->first) && it->second.trim &&
                    (it->second.usage.cpu || it->second.usage.gpu) &&
                    (oldest == participants_.end() ||
                     it->second.touched < oldest->second.touched)) {
                    oldest = it;
                }
            }
            if (oldest == participants_.end()) {
                throw std::runtime_error("Shared resource budget exhausted loading " +
                                         participants_.at(id).name +
                                         "; active resources are protected");
            }
            const auto before = oldest->second.usage;
            const auto after = oldest->second.trim();
            oldest->second.usage = after;
            oldest->second.touched = ++clock_;
            if (after.cpu >= before.cpu && after.gpu >= before.gpu) {
                pinned.insert(oldest->first);
            }
        }
    }
};
inline Coordinator& shared() {
    static Coordinator instance;
    return instance;
}
class Client {
  public:
    Client(std::string name, std::function<Usage()> trim) {
        shared().attach(this, std::move(name), std::move(trim));
    }
    ~Client() {
        shared().detach(this);
    }
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    void report(Usage usage) {
        shared().report(this, usage);
    }
    void admit(Usage usage) {
        shared().admit(this, usage);
    }
};
} // namespace ResourceBudget
