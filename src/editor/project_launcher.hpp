#pragma once
#include "editor/editor_theme.hpp"
#include "editor/recent_projects.hpp"
#include "platform/project_dialog.hpp"
#include <SDL3/SDL.h>
#include <cmath>
#include <functional>
#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

inline bool showProjectStartupSplash(SDL_Window* window, const std::string& lastProject) {
    SDL_SetWindowTitle(window, "LegacyEngine | Starting");
    const auto started = SDL_GetTicksNS();
    constexpr Uint64 minimumSplashNs = 180000000;
    constexpr Uint64 frameBudgetNs = 16666667;
    do {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                return false;
            }
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.035f, .045f, .065f, 1));
        ImGui::Begin("##ProjectStartupSplash",
                     nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                         ImGuiWindowFlags_NoInputs);
        const auto origin = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilledMultiColor(origin,
                                      ImVec2(origin.x + size.x, origin.y + size.y),
                                      IM_COL32(22, 39, 64, 255),
                                      IM_COL32(13, 24, 42, 255),
                                      IM_COL32(7, 10, 17, 255),
                                      IM_COL32(10, 15, 24, 255));
        const ImVec2 center(origin.x + size.x * .5f, origin.y + size.y * .5f - 38.f);
        draw->AddCircle(center, 35.f, IM_COL32(75, 158, 255, 150), 64, 2.f);
        draw->AddCircle(center, 25.f, IM_COL32(105, 190, 255, 220), 64, 3.f);
        draw->AddCircleFilled(center, 8.f, IM_COL32(116, 195, 255, 255));
        const char* brand = "LEGACY ENGINE";
        const auto brandSize = ImGui::CalcTextSize(brand);
        draw->AddText(ImVec2(origin.x + (size.x - brandSize.x) * .5f, center.y + 58.f),
                      IM_COL32(226, 235, 248, 255),
                      brand);
        const char* tagline = "Build worlds. Bring them to life.";
        const auto taglineSize = ImGui::CalcTextSize(tagline);
        draw->AddText(ImVec2(origin.x + (size.x - taglineSize.x) * .5f, center.y + 83.f),
                      IM_COL32(134, 153, 179, 255),
                      tagline);
        const auto projectName = lastProject.empty()
                                     ? std::string{}
                                     : std::filesystem::path(lastProject).stem().string();
        const auto status = projectName.empty() ? std::string("Preparing your workspace")
                                                : std::string("Opening ") + projectName;
        const auto statusSize = ImGui::CalcTextSize(status.c_str());
        draw->AddText(ImVec2(origin.x + (size.x - statusSize.x) * .5f, center.y + 128.f),
                      IM_COL32(194, 207, 225, 255),
                      status.c_str());
        const float barWidth = std::min(300.f, std::max(1.f, size.x - 40.f));
        const ImVec2 barMin(center.x - barWidth * .5f, center.y + 158.f);
        const ImVec2 barMax(barMin.x + barWidth, barMin.y + 3.f);
        draw->AddRectFilled(barMin, barMax, IM_COL32(42, 54, 72, 255), 2.f);
        const float phase = float(std::fmod(double(ImGui::GetTime()), 1.2) / 1.2);
        const float segment = barWidth * .24f;
        const float segmentX = barMin.x + (barWidth - segment) * phase;
        draw->AddRectFilled(ImVec2(segmentX, barMin.y),
                            ImVec2(segmentX + segment, barMax.y),
                            IM_COL32(89, 168, 255, 255),
                            2.f);
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::Render();
        int width = 1, height = 1;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, width, height);
        glClearColor(.035f, .045f, .065f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
        const auto elapsed = SDL_GetTicksNS() - started;
        if (elapsed < frameBudgetNs) {
            SDL_DelayNS(frameBudgetNs - elapsed);
        }
    } while (SDL_GetTicksNS() - started < minimumSplashNs);
    return true;
}

// A standalone startup loop: no dockspace, scene, tool windows or editor shortcuts
// are submitted until a project has been successfully created/opened and warmed.
inline bool
launchProject(SDL_Window* window,
              RecentProjects& recent,
              const std::function<bool(const ProjectDialog::Result&, std::string&)>& open) {
    ProjectDialog picker;
    std::string error;
    const std::string lastProject = recent.paths().empty() ? std::string{} : recent.paths().front();
    if (!showProjectStartupSplash(window, lastProject)) {
        return false;
    }
    if (!lastProject.empty()) {
        ProjectDialog::Result previous;
        previous.path = lastProject;
        std::error_code ec;
        if (!std::filesystem::is_regular_file(lastProject, ec)) {
            error = "The last project could not be found. Open it from its new location.";
        } else if (open(previous, error)) {
            return true;
        }
        if (error.empty()) {
            error = "The last project could not be opened. Choose another project or try again.";
        }
    }
    SDL_SetWindowTitle(window, "LegacyEngine | Projects");
    while (true) {
        const Uint64 started = SDL_GetTicksNS();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                return false;
            }
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        auto* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.035f, .045f, .065f, 1));
        ImGui::Begin("##ProjectLauncher",
                     nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking);
        auto* draw = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        draw->AddRectFilledMultiColor(origin,
                                      ImVec2(origin.x + size.x, origin.y + 210),
                                      IM_COL32(25, 43, 69, 255),
                                      IM_COL32(17, 29, 49, 255),
                                      IM_COL32(9, 12, 18, 255),
                                      IM_COL32(9, 12, 18, 255));
        const float margin = std::max(18.f, std::min(64.f, size.x * .06f));
        ImGui::SetCursorPos(ImVec2(margin, 32));
        ImGui::BeginChild("Content",
                          ImVec2(std::max(1.f, size.x - margin * 2), std::max(1.f, size.y - 50)),
                          false);
        ImGui::TextColored(ImVec4(.43f, .72f, 1, 1), "L E G A C Y E N G I N E");
        ImGui::Dummy(ImVec2(0, 10));
        ImGui::SetWindowFontScale(size.x < 600 ? 1.3f : 1.8f);
        ImGui::TextWrapped("Make something extraordinary.");
        ImGui::SetWindowFontScale(1.f);
        ImGui::TextDisabled("Start a new world, or pick up where you left off.");
        ImGui::Dummy(ImVec2(0, 22));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(18, 14));
        ImGui::BeginDisabled(picker.pending());
        const float available = ImGui::GetContentRegionAvail().x;
        const bool compact = available < 540;
        const float buttonWidth = compact ? available : std::min(280.f, (available - 16) * .5f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.16f, .38f, .67f, 1));
        if (ImGui::Button("\xef\x81\xa7  New Project", ImVec2(buttonWidth, 60))) {
            picker.show(window, true, {});
        }
        ImGui::PopStyleColor();
        if (!compact) {
            ImGui::SameLine(0, 16);
        }
        if (ImGui::Button("\xef\x81\xbc  Open Project", ImVec2(buttonWidth, 60))) {
            picker.show(window, false, {});
        }
        ImGui::Dummy(ImVec2(0, 25));
        ImGui::TextUnformatted("RECENT PROJECTS");
        ImGui::SameLine();
        ImGui::TextDisabled("/ %d", int(recent.paths().size()));
        ImGui::Separator();
        if (recent.paths().empty()) {
            ImGui::Dummy(ImVec2(0, 20));
            ImGui::TextDisabled("Your next project starts here.");
            ImGui::TextWrapped(
                "Create a project or open a .legacy file. Recently opened projects will appear in this list.");
        }
        for (const auto& path : recent.paths()) {
            std::error_code ec;
            const bool exists = std::filesystem::is_regular_file(path, ec);
            ImGui::PushID(path.c_str());
            const auto position = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(
                position,
                ImVec2(position.x + available, position.y + 63),
                IM_COL32(18, 26, 39, 255),
                8.f);
            if (ImGui::Selectable("##project", false, ImGuiSelectableFlags_None, ImVec2(0, 65))) {
                if (exists) {
                    picker.openRecent(path);
                } else {
                    error = "Project not found. Use Open Project to locate its new location.";
                }
            }
            draw = ImGui::GetWindowDrawList();
            draw->AddText(ImVec2(position.x + 12, position.y + 12),
                          IM_COL32(115, 177, 242, 255),
                          "\xef\x86\xb2");
            const float textX = position.x + 48;
            draw->PushClipRect(ImVec2(textX, position.y),
                               ImVec2(position.x + available - 8, position.y + 65),
                               true);
            draw->AddText(ImVec2(textX, position.y + 6),
                          exists ? IM_COL32(226, 234, 246, 255) : IM_COL32(179, 133, 123, 255),
                          std::filesystem::path(path).stem().string().c_str());
            draw->AddText(
                ImVec2(textX, position.y + 32), IM_COL32(130, 146, 169, 255), path.c_str());
            draw->PopClipRect();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s%s", path.c_str(), exists ? "" : "\nFile not found");
            }
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        if (!error.empty()) {
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, .55f, .45f, 1));
            ImGui::TextWrapped("%s", error.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::PopStyleVar(2);
        ImGui::EndChild();
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ProjectDialog::drawAll();
        ImGui::Render();
        int width = 1, height = 1;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, width, height);
        glClearColor(.035f, .045f, .065f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
        if (auto result = picker.poll()) {
            if (!result->error.empty()) {
                error = result->error;
            } else if (!result->path.empty()) {
                error.clear();
                if (open(*result, error)) {
                    return true;
                }
            }
        }
        // Launcher has no simulation. Avoid spinning with VSync disabled/backgrounded.
        const auto elapsed = SDL_GetTicksNS() - started;
        if (elapsed < 16666667) {
            SDL_DelayNS(16666667 - elapsed);
        }
    }
}
