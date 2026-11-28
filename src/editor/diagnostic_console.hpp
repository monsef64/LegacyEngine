#pragma once
#include "editor/editor_layout.hpp"
#include <deque>
#include <string>
#include <string_view>

// Read-only engine diagnostics. No interpreter or command execution.
class DiagnosticConsole {
  public:
    void message(std::string_view text) {
        if (lines_.size() == 1000) {
            lines_.pop_front();
        }
        lines_.emplace_back(text.substr(0, 8192));
    }
    void draw(const EditorLayout* layout = nullptr) {
        if (dockedEditor && !panelOpen[4]) {
            return;
        }
        if (layout) {
            placeEditorPanel(layout->console);
        }
        if (beginEditorPanel("Console", layout ? fixedPanelFlags : 0)) {
            if (ImGui::Button("Clear")) {
                lines_.clear();
            }
            ImGui::SameLine();
            if (ImGui::Button("Copy all")) {
                std::string text;
                for (const auto& line : lines_) {
                    text += line + "\n";
                }
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::Separator();
            ImGui::BeginChild("Transcript",
                              ImVec2(0, 0),
                              ImGuiChildFlags_None,
                              ImGuiWindowFlags_HorizontalScrollbar);
            for (const auto& line : lines_) {
                ImGui::TextUnformatted(line.c_str());
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }

  private:
    std::deque<std::string> lines_;
};
