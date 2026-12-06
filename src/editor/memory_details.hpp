#pragma once
#include "core/diagnostic_log.hpp"
#include "core/resource_budget.hpp"
#include "editor/editor_help.hpp"
#include "platform/resident_memory.hpp"
#include <imgui.h>

inline void drawResidentMemoryDetails(bool paused) {
    if (!ImGui::CollapsingHeader("Resident RAM details (OS pages)")) {
        return;
    }
    static ResidentMemory snapshot;
    static bool periodic = false;
    static auto captured = std::chrono::steady_clock::time_point{};
    static std::string saved, error;
    bool refresh = ImGui::Button("Capture resident pages");
    ImGui::SameLine();
    ImGui::Checkbox("Capture every 5s while open", &periodic);
    const auto now = std::chrono::steady_clock::now();
    refresh |= periodic && !paused && now - captured >= std::chrono::seconds(5);
    if (refresh) {
        snapshot.capture();
        captured = now;
        Diagnostics::record("memory.capture", [&] {
            return "rss=" + std::to_string(snapshot.total.rss) +
                   " pss=" + std::to_string(snapshot.total.pss) +
                   " private=" + std::to_string(snapshot.total.privateBytes) +
                   " shared=" + std::to_string(snapshot.total.sharedBytes) +
                   " mappings=" + std::to_string(snapshot.total.mappings) +
                   " error=" + snapshot.error;
        });
    }
    ImGui::TextWrapped(
        "OS resident pages, not engine allocation ownership. A 500 MiB process cannot honestly be split into engine subsystems without allocator tracing. Anonymous heaps include many systems and allocator-retained pages. Engine estimates below overlap these pages: do not add them to RSS.");
    if (!snapshot.error.empty()) {
        ImGui::TextWrapped("%s", snapshot.error.c_str());
    }
    if (!snapshot.available) {
        ImGui::TextDisabled("Capture to read the process page mappings.");
        return;
    }
    constexpr double mib = 1024. * 1024.;
    ImGui::TextWrapped("%s", snapshot.method.c_str());
    ImGui::Text("Snapshot age %.1fs | %zu mappings",
                std::chrono::duration<double>(now - captured).count(),
                snapshot.total.mappings);
    ImGui::Text("Resident: %.3f MiB (%llu bytes)",
                snapshot.total.rss / mib,
                static_cast<unsigned long long>(snapshot.total.rss));
    ImGui::Text("Private %.3f | Shared %.3f | Swap %.3f MiB",
                snapshot.total.privateBytes / mib,
                snapshot.total.sharedBytes / mib,
                snapshot.total.swap / mib);
    if (snapshot.hasPss) {
        ImGui::Text("Proportional resident (PSS): %.3f MiB", snapshot.total.pss / mib);
    }
    if (ImGui::Button("Save resident report + log snapshot")) {
        try {
            const auto directory = Diagnostics::directory();
            std::filesystem::create_directories(directory);
            const auto file = directory / "resident-memory.txt";
            std::ofstream output(file, std::ios::binary | std::ios::trunc);
            output << snapshot.text()
                   << "\nManaged cache allocation estimates (NOT resident attribution):\n";
            for (const auto& row : ResourceBudget::shared().breakdown()) {
                output << row.name << " cpu_bytes=" << row.usage.cpu
                       << " gpu_bytes=" << row.usage.gpu << '\n';
            }
            output.close();
            if (!output) {
                throw std::runtime_error("Cannot write memory report");
            }
            saved = file.string();
            error.clear();
            Diagnostics::record("memory.report", [&] { return saved; }, true);
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    if (!saved.empty()) {
        ImGui::TextWrapped("Saved: %s", saved.c_str());
    }
    if (!error.empty()) {
        ImGui::TextWrapped("%s", error.c_str());
    }
    static ImGuiTextFilter filter;
    filter.Draw("Filter mapped name");
    if (ImGui::BeginTable("ResidentMappings",
                          6,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                          ImVec2(0, 280))) {
        for (const auto* label :
             {"Mapping / group", "RSS MiB", "Private", "Shared", "PSS", "Swap"}) {
            ImGui::TableSetupColumn(label);
        }
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();
        for (const auto& row : snapshot.rows) {
            if (!filter.PassFilter(row.name.c_str())) {
                continue;
            }
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row.name.c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%zu mappings; %.3f MiB virtual address space (not RAM)",
                                  row.mappings,
                                  row.virtualBytes / mib);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", row.rss / mib);
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", row.privateBytes / mib);
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", row.sharedBytes / mib);
            ImGui::TableNextColumn();
            if (snapshot.hasPss) {
                ImGui::Text("%.3f", row.pss / mib);
            } else {
                ImGui::TextUnformatted("n/a");
            }
            ImGui::TableNextColumn();
            ImGui::Text("%.3f", row.swap / mib);
        }
        ImGui::EndTable();
    }
}

inline void drawDiagnosticLogging() {
    if (!ImGui::CollapsingHeader("Detailed diagnostic logging")) {
        return;
    }
    bool enabled = Diagnostics::detailed.load();
    if (ImGui::Checkbox("Detailed resource lifecycle events", &enabled)) {
        Diagnostics::detailed.store(enabled);
    }
    ImGui::TextWrapped("Log directory: %s", Diagnostics::directory().string().c_str());
    editorHelp(
        "engine.log + 3 rotated files, 8 MiB each. Includes SDL messages, model load queue/results, audio decoding/streaming, budget reclamation/rejection and requested memory snapshots. No per-frame draw/property tracing. Logs may contain local asset paths and script messages; review before sharing.");
    const auto error = Diagnostics::error();
    if (!error.empty()) {
        ImGui::TextWrapped("Logging error: %s", error.c_str());
    }
}
