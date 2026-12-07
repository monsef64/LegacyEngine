#pragma once
#include "core/diagnostic_log.hpp"
#include "core/streaming_budget.hpp"
#include "memory/budget.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

// Main-thread resident-cache coordinator, not a process/driver allocation limit.
// Callbacks run synchronously on the owning thread (including OpenGL eviction).
// Decode jobs must never access this registry. Each client reports measured or
// conservative resident bytes; active resources are excluded by its trim callback.
// Callbacks must not reenter admission or mutate participant registration.
namespace ResourceBudget {
struct Usage {
    std::size_t cpu = 0, gpu = 0;
};
struct Participant {
    std::string name;
    Usage usage;
    std::function<Usage()> trim;
    std::size_t touched = 0;
    std::uint64_t stalledAdmission = 0;
    bool enforceCpu = true;
    bool enforceGpu = true;
};
class Coordinator {
    std::map<const void*, Participant> participants_;
    std::size_t clock_ = 0;
    std::uint64_t admission_ = 0;
    unsigned remainingReclaims_ = 8, usedReclaims_ = 0;

  public:
    // Once per application/loading frame. Caps logical reclaim callbacks, not
    // bytes/GL calls inside an atomic callback. Shared streaming admission also
    // gates callbacks by operation count and accumulated synchronous time.
    void beginFrame(unsigned maxReclaims = 8) noexcept {
        Streaming::shared().beginFrame();
        remainingReclaims_ = maxReclaims;
        usedReclaims_ = 0;
    }
    unsigned remainingReclaims() const noexcept {
        return remainingReclaims_;
    }
    unsigned usedReclaims() const noexcept {
        return usedReclaims_;
    }
    Usage reclaim(const void* id) {
        auto& p = participants_.at(id);
        if (!p.trim) {
            return p.usage;
        }
        if (!remainingReclaims_) {
            throw Deferred{};
        }
        Streaming::Work streamWork(0); // elapsed time + shared operation admission
        --remainingReclaims_;
        ++usedReclaims_; // charge even a throwing/no-progress callback
        const auto after = p.trim();
        p.usage = after;
        p.touched = ++clock_;
        return after;
    }
    // Worker allocation failures only publish fixed-size requests in Budget.
    // Reclaim runs here on the owner thread, within the same per-frame callback,
    // operation and elapsed-time allowance as ordinary cache admission. Never
    // attempt GL eviction from allocator callbacks or a Jolt/decode worker.
    void recoverPressure(LowMemory::Budget& budget) {
        const auto requests = budget.takePressureRequests();
        for (std::size_t i = 0; i < requests.size(); ++i) {
            const auto bytes = requests[i];
            const auto tag = static_cast<LowMemory::Tag>(i);
            if (!bytes || budget.fits(tag, bytes)) {
                continue;
            }
            if (++admission_ == 0) {
                for (auto& entry : participants_) {
                    entry.second.stalledAdmission = 0;
                }
                ++admission_;
            }
            const auto round = admission_;
            while (!budget.fits(tag, bytes)) {
                auto oldest = participants_.end();
                for (auto it = participants_.begin(); it != participants_.end(); ++it) {
                    if (it->second.trim && it->second.usage.cpu &&
                        it->second.stalledAdmission != round &&
                        (oldest == participants_.end() ||
                         it->second.touched < oldest->second.touched)) {
                        oldest = it;
                    }
                }
                if (oldest == participants_.end()) {
                    break; // active set remains protected
                }
                const auto before = oldest->second.usage.cpu;
                try {
                    const auto after = reclaim(oldest->first);
                    if (after.cpu >= before) {
                        oldest->second.stalledAdmission = round;
                    }
                } catch (const Deferred&) {
                    // No spin: retries resume next frame after limits reset.
                    for (std::size_t pending = i; pending < requests.size(); ++pending) {
                        if (requests[pending]) {
                            budget.requestPressure(static_cast<LowMemory::Tag>(pending),
                                                   requests[pending]);
                        }
                    }
                    return;
                } catch (...) {
                    // A failing cache cannot take the loading loop down or
                    // repeatedly consume all reclaim slots in the same round.
                    oldest->second.stalledAdmission = round;
                }
            }
        }
    }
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
    void attach(const void* id,
                std::string name,
                std::function<Usage()> trim,
                bool enforceCpu = true,
                bool enforceGpu = true) {
        participants_.emplace(
            id,
            Participant{std::move(name), {}, std::move(trim), ++clock_, 0, enforceCpu, enforceGpu});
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
        // Reporting retains measured bytes even for accounting-only domains.
        const auto& requester = participants_.at(id);
        if (!requester.enforceCpu) {
            target.cpu = 0;
        }
        if (!requester.enforceGpu) {
            target.gpu = 0;
        }
        if (!requester.enforceCpu && !requester.enforceGpu) {
            return;
        }
        if (target.cpu > limit.cpu || target.gpu > limit.gpu) {
            Diagnostics::record("budget.reject", [&] {
                return participants_.at(id).name + " request cpu=" + std::to_string(target.cpu) +
                       " gpu=" + std::to_string(target.gpu);
            });
            throw std::runtime_error("Resource request exceeds shared cache limit: " +
                                     participants_.at(id).name);
        }
        auto fits = [&] {
            Usage all;
            for (const auto& entry : participants_) {
                if (entry.second.enforceCpu) {
                    all.cpu += entry.second.usage.cpu;
                }
                if (entry.second.enforceGpu) {
                    all.gpu += entry.second.usage.gpu;
                }
            }
            auto old = participants_.at(id).usage;
            if (!participants_.at(id).enforceCpu) {
                old.cpu = 0;
            }
            if (!participants_.at(id).enforceGpu) {
                old.gpu = 0;
            }
            return target.cpu <= limit.cpu && target.gpu <= limit.gpu &&
                   all.cpu - old.cpu <= limit.cpu - target.cpu &&
                   all.gpu - old.gpu <= limit.gpu - target.gpu;
        };
        if (++admission_ == 0) {
            for (auto& p : participants_) {
                p.second.stalledAdmission = 0;
            }
            ++admission_;
        }
        const auto admission = admission_;
        while (!fits()) {
            auto oldest = participants_.end();
            for (auto it = participants_.begin(); it != participants_.end(); ++it) {
                if (it->first != id && it->second.stalledAdmission != admission &&
                    it->second.trim &&
                    ((it->second.enforceCpu && it->second.usage.cpu) ||
                     (it->second.enforceGpu && it->second.usage.gpu)) &&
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
            const auto after = reclaim(oldest->first);
            Diagnostics::record("budget.reclaim", [&] {
                return oldest->second.name + " cpu=" + std::to_string(before.cpu) + "->" +
                       std::to_string(after.cpu) + " gpu=" + std::to_string(before.gpu) + "->" +
                       std::to_string(after.gpu);
            });
            if (after.cpu >= before.cpu && after.gpu >= before.gpu) {
                oldest->second.stalledAdmission = admission;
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
    Client(std::string name,
           std::function<Usage()> trim,
           bool enforceCpu = true,
           bool enforceGpu = true) {
        shared().attach(this, std::move(name), std::move(trim), enforceCpu, enforceGpu);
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
    Usage reclaim() {
        return shared().reclaim(this);
    }
};
} // namespace ResourceBudget
