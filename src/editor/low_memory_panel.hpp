#pragma once
#include "core/ecs.hpp"
#include "core/resource_budget.hpp"
#include "core/streaming_budget.hpp"
#include "editor/editor_help.hpp"
#include "memory/level_memory.hpp"
#include "memory/resource_cache.hpp"
#include <imgui.h>
inline void drawLowMemoryPanel(const World& world) {
    if (!ImGui::TreeNode("Low-memory core (adopted allocations only)")) {
        return;
    }
    const auto& budget = LowMemory::coreBudget();
    constexpr double mib = 1024. * 1024.;
    ImGui::Text("Tracked %.2f MiB; peak %.2f; budget %.2f",
                budget.current() / mib,
                budget.peak() / mib,
                budget.limit() / mib);
    editorHelp(
        "Not process RSS or GPU memory. ECS pages/metadata, particle storage, mesh metadata and material cache nodes are tracked. Nested strings, most asset maps and driver allocations are not fully tracked.");
    const auto roots = LowMemory::LevelRoot::totals();
    ImGui::Text("All World roots: %zu; backing %.2f MiB; lifetime peak %.2f MiB",
                roots.roots,
                roots.reserved / mib,
                roots.peakReserved / mib);
    const auto& root = world.levelMemory();
    ImGui::Text("World level root: %.2f MiB used / %.2f reserved; cap %.2f",
                root.used() / mib,
                root.reserved() / mib,
                root.limit() / mib);
    ImGui::Text("Loaded sample: %.2f MiB used; load reservation peak %.2f MiB",
                root.steady() / mib,
                root.loadPeak() / mib);
    editorHelp(
        "Component pages and entity/index arrays are root-backed. Terrain payloads and script field nodes are tracked separately; VM blocks use Scripts. Physics uses system allocation and is excluded from these tracked totals. General strings and other nested allocations are not fully tracked.");
    const auto& reclaim = ResourceBudget::shared();
    ImGui::Text("Shared cache reclaim callbacks: %u used; %u left this frame",
                reclaim.usedReclaims(),
                reclaim.remainingReclaims());
    editorHelp(
        "Reclaim callback count is bounded, not its byte/time cost. Legacy resident-cache limits are separate from tracked CPU and process RAM.");
    const auto& streaming = Streaming::shared();
    const auto& work = streaming.stats();
    ImGui::Text("Streaming: %u ops; %.2f MiB; %.3f ms; %u deferred",
                work.operations,
                work.bytes / mib,
                std::chrono::duration<double, std::milli>(work.elapsed).count(),
                work.deferred);
    ImGui::Text("Allowance: %u ops / %.2f MiB / %.2f ms; oversized %.2f MiB",
                streaming.limits.operations,
                streaming.limits.bytes / mib,
                streaming.limits.time.count() / 1000.,
                work.oversizedBytes / mib);
    editorHelp(
        "Cooperative admission, not a hard GL deadline: one oversized atomic asset may run alone. Time counts synchronous admitted work, not worker decode or total frame time.");
    for (std::size_t i = 0; i < LowMemory::tagCount; ++i) {
        auto t = static_cast<LowMemory::Tag>(i);
        const auto r = budget.usage(t);
        ImGui::Text("%s: %.3f / %.1f MiB; peak %.3f; %u blocks",
                    LowMemory::Budget::name(t),
                    r.current / mib,
                    r.limit / mib,
                    r.peak / mib,
                    r.blocks);
    }
    for (std::size_t i = 0; i < 16; ++i) {
        if (auto* c = LowMemory::ResourceCache::registered(i)) {
            auto s = c->stats();
            auto requests = s.hits + s.misses;
            ImGui::Text("Cache %zu: %u ready, %u queued; hit %.1f%%; GPU %.2f MiB",
                        i,
                        s.live,
                        s.queued,
                        requests ? 100. * s.hits / requests : 0.,
                        s.gpuBytes / mib);
        }
    }
    for (std::size_t i = 0; i < 16; ++i) {
        if (auto* level = LowMemory::LevelMemory::registered(i)) {
            ImGui::Text("Level %zu: arena used %.3f MiB; after-load %.3f; lifetime arena peak %.3f",
                        i,
                        level->arenaUsed() / mib,
                        level->steady() / mib,
                        level->loadPeak() / mib);
        }
    }
    ImGui::TreePop();
}
