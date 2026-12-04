#pragma once
#include "core/diagnostic_log.hpp"
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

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
    struct Breakdown {
        std::string name;
        Usage usage;
    };
    std::vector<Breakdown> breakdown() const {
        std::vector<Breakdown> rows;
        for (const auto& entry : participants_) {
            rows.push_back({entry.second.name, entry.second.usage});
        }
        return rows;
    }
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
            Diagnostics::record("budget.reject", [&] {
                return participants_.at(id).name + " request cpu=" + std::to_string(target.cpu) +
                       " gpu=" + std::to_string(target.gpu);
            });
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
                Diagnostics::record("budget.pinned", [&] {
                    return participants_.at(id).name +
                           " active set prevents admission cpu=" + std::to_string(target.cpu) +
                           " gpu=" + std::to_string(target.gpu);
                });
                throw std::runtime_error("Shared resource budget exhausted loading " +
                                         participants_.at(id).name +
                                         "; active resources are protected");
            }
            const auto before = oldest->second.usage;
            const auto after = oldest->second.trim();
            Diagnostics::record("budget.reclaim", [&] {
                return oldest->second.name + " cpu=" + std::to_string(before.cpu) + "->" +
                       std::to_string(after.cpu) + " gpu=" + std::to_string(before.gpu) + "->" +
                       std::to_string(after.gpu);
            });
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
