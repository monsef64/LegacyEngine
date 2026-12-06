#pragma once
#include "audio/audio_system.hpp"
#include "core/profiler.hpp"
#include "editor/editor_help.hpp"
#include "editor/editor_history.hpp"
#include "editor/low_memory_panel.hpp"
#include "editor/memory_details.hpp"
#include "platform/process_usage.hpp"
#include "rendering/renderer.hpp"
#include <glad/gl.h>
#include <imgui.h>
inline void drawProfiler(FrameProfiler& profiler,
                         bool& visible,
                         const World& world,
                         const Renderer& renderer,
                         const AudioSystem& audio,
                         const EditorHistory& history) {
    if (!visible) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(690, 530), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Profiler", &visible)) {
        ImGui::Checkbox("Pause sampling", &profiler.paused);
        drawLowMemoryPanel(world);
        static ProcessUsage usage;
        static GLint vramTotal = 0, vramFree = 0;
        static auto gpuChecked = std::chrono::steady_clock::time_point{};
        if (!profiler.paused) {
            usage.sample();
            const auto now = std::chrono::steady_clock::now();
            if (now - gpuChecked >= std::chrono::seconds(1)) {
                gpuChecked = now;
                if (SDL_GL_ExtensionSupported("GL_NVX_gpu_memory_info")) {
                    glGetIntegerv(0x9048, &vramTotal); // TOTAL_AVAILABLE_MEMORY_NVX, KiB
                    glGetIntegerv(0x9049, &vramFree);  // CURRENT_AVAILABLE_VIDMEM_NVX, KiB
                }
            }
        }
        if (usage.cpuAvailable) {
            ImGui::Text("Process CPU: %.1f%% (all logical cores)", usage.cpuPercent);
        } else {
            ImGui::TextDisabled("Process CPU: awaiting sample");
        }
        if (usage.memoryAvailable) {
            ImGui::Text("Process RAM (resident): %.1f MiB",
                        double(usage.residentBytes) / (1024 * 1024));
        } else {
            ImGui::TextDisabled("Process RAM: unavailable on this platform");
        }
        drawResidentMemoryDetails(profiler.paused);
        drawDiagnosticLogging();
        if (vramTotal > 0) {
            ImGui::Text("GPU memory used: %.1f / %.1f MiB (device-wide)",
                        double(vramTotal - vramFree) / 1024,
                        double(vramTotal) / 1024);
        } else {
            ImGui::TextDisabled("GPU memory usage: driver does not expose GL_NVX_gpu_memory_info");
        }
        if (ImGui::CollapsingHeader("Memory breakdown", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("Visual poses (last view): %u updated, %u reused",
                        renderer.poseUpdates,
                        renderer.poseReused);
            ImGui::Text("Mesh BVH (last view): %zu sphere checks / %zu meshes; %zu groups rejected",
                        renderer.visibilityStats.leaves,
                        renderer.visibilityTotal,
                        renderer.visibilityStats.rejected);
            const auto cacheUsage = ResourceBudget::shared().total();
            const auto cacheLimit = ResourceBudget::shared().limit;
            ImGui::Text("Shared caches CPU %.1f / %.1f MiB; GPU %.1f / %.1f MiB",
                        cacheUsage.cpu / (1024.f * 1024),
                        cacheLimit.cpu / (1024.f * 1024),
                        cacheUsage.gpu / (1024.f * 1024),
                        cacheLimit.gpu / (1024.f * 1024));

            if (ImGui::TreeNode("Managed cache allocations by owner (not RSS)")) {
                for (const auto& row : ResourceBudget::shared().breakdown()) {
                    ImGui::Text("%s: CPU %.3f MiB; GPU %.3f MiB",
                                row.name.c_str(),
                                row.usage.cpu / (1024. * 1024.),
                                row.usage.gpu / (1024. * 1024.));
                }
                ImGui::TreePop();
            }
            static Renderer::MemoryUsage memory;
            static std::size_t sceneBytes = 0, undoBytes = 0, audioBytes = 0, clips = 0;
            static auto sampled = std::chrono::steady_clock::time_point{};
            const auto now = std::chrono::steady_clock::now();
            if (!profiler.paused && now - sampled >= std::chrono::seconds(1)) {
                sampled = now;
                memory = renderer.memoryUsage();
                sceneBytes = world.storageBytes();
                undoBytes = history.storageBytes();
                audioBytes = audio.memoryBytes();
                clips = audio.cachedClipCount();
            }
            constexpr double mib = 1024.0 * 1024.0;
            ImGui::Text("Scene component pools: %.2f MiB", sceneBytes / mib);
            ImGui::Text("Undo/redo pools + signatures: %.2f MiB", undoBytes / mib);
            ImGui::Text(
                "Audio decoded PCM + voices: %.2f MiB (%zu clips)", audioBytes / mib, clips);
            ImGui::Text("Collider visualization vertices (CPU): %.2f MiB",
                        memory.colliderCpu / mib);
            ImGui::Text("Physics scratch reserve: 1 MiB + temporary overflow");
            ImGui::Separator();
            ImGui::Text("Mesh vertex buffers (GPU): %.2f MiB (%zu meshes)",
                        memory.meshGpu / mib,
                        memory.meshCount);
            ImGui::Text("Material textures (GPU estimate): %.2f MiB", memory.textureGpu / mib);
            ImGui::Text("Shadow atlas (GPU estimate): %.2f MiB", memory.shadowGpu / mib);
            ImGui::Text("Model runtime data (CPU estimate): %.2f MiB (%zu records)",
                        memory.modelRuntimeCpu / mib,
                        memory.modelRecordCount);
            editorHelp(
                "Partial accounting, not a sum of process RAM. Pool estimates exclude component-owned strings/vectors, shared terrain, animation data, scripts, audio device buffers and physics bodies. GPU resources may also use driver/system RAM. Render targets, previews, fonts, allocator overhead and driver caches are not attributed here.");
        }
        if (ImGui::CollapsingHeader("CDLOD terrain")) {
            ImGui::Checkbox("CDLOD enabled", &Terrains::cdlodEnabled);
            ImGui::Checkbox("CDLOD GPU timer queries", &Terrains::cdlodTimers);
            const auto& stats = renderer.terrainCounters();
            ImGui::Text("Nodes tested %u; subtree rejects %u; visible nodes %u",
                        stats.tested,
                        stats.culled,
                        stats.visibleNodes);
            ImGui::Text("Instances %u; draws %u", stats.instances, stats.drawCalls);
            if (stats.gpuTimeAvailable) {
                ImGui::Text("GPU %.3f ms (asynchronous last results)", stats.gpuMs);
            }
        }
        const auto frame = profiler.stats();
        ImGui::SameLine();
        ImGui::Text("%zu / %zu frames", profiler.count, profiler.capacity);
        ImGui::Text("Frame: %.2f ms | Average: %.2f ms (%.0f FPS) | Peak: %.2f ms",
                    frame.last,
                    frame.average,
                    frame.average > 0 ? 1000 / frame.average : 0,
                    frame.peak);
        float plot[FrameProfiler::capacity]{};
        for (std::size_t i = 0; i < profiler.count; ++i) {
            plot[i] = float(profiler
                                .history[(profiler.next + profiler.capacity - profiler.count + i) %
                                         profiler.capacity]
                                .total);
        }
        ImGui::PlotLines("Frame ms",
                         plot,
                         int(profiler.count),
                         0,
                         nullptr,
                         0,
                         std::max(20.0f, float(frame.peak)),
                         ImVec2(0, 75));
        editorHelp(
            "CPU wall time, including driver calls and vsync wait; not GPU execution time. Render sub-rows are nested within Scene/Game and must not be added to the frame total.");
        if (ImGui::BeginTable("Costs",
                              5,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders |
                                  ImGuiTableFlags_SizingStretchProp)) {
            for (const char* title : {"Subsystem", "Last ms", "Avg ms", "Peak ms", "Avg frame %"}) {
                ImGui::TableSetupColumn(title);
            }
            ImGui::TableHeadersRow();
            for (std::size_t i = 0; i < FrameProfiler::parts; ++i) {
                auto stats = profiler.stats(int(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(profileNames[i]);
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", stats.last);
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", stats.average);
                ImGui::TableNextColumn();
                ImGui::Text("%.3f", stats.peak);
                ImGui::TableNextColumn();
                ImGui::Text("%.1f%%", frame.average > 0 ? 100 * stats.average / frame.average : 0);
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();
}
