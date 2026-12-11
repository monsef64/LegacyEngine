#pragma once
#include "editor/custom_themes.hpp"
#include "editor/editor_help.hpp"
#include "editor/editor_palette.hpp"
#include "editor/value_context.hpp"
#include "scene/editor_grid.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <sstream>
struct EditorSettings {
    bool external = false, visible = false, alwaysShowColliders = false, gpuInstancing = true;
    int theme = 0;
    std::string customTheme, themeErrors;
    std::vector<EditorThemes::Custom> customThemes;
    std::filesystem::path themeRoot;
    bool themesVisible = false;
    std::filesystem::path themePreference() const {
        return file().parent_path() / "custom-theme.txt";
    }
    void refreshThemes(const std::filesystem::path& root) {
        themeRoot = root;
        std::error_code ec;
        auto cwd = std::filesystem::current_path(ec);
        std::vector<std::filesystem::path> folders;
        if (!ec) {
            folders.push_back(cwd / "Themes");
        }
        if (!root.empty()) {
            folders.push_back(root / "Themes");
        }
        customThemes = EditorThemes::discover(folders, themeErrors);
        if (!customTheme.empty()) {
            auto found = std::find_if(customThemes.begin(), customThemes.end(), [&](const auto& t) {
                return t.path.string() == customTheme;
            });
            if (found != customThemes.end()) {
                ImGui::GetStyle() = found->style;
            } else {
                themeErrors +=
                    "Selected theme unavailable; using Midnight Blue: " + customTheme + "\n";
                applyEditorPalette(0);
            }
        }
    }
    int filePicker = 0;     // Reserved legacy settings slot; SDL always chooses the dialog.
    int externalEditor = 0; // Legacy serialized slot; retained for compatibility.
    int codeEditor = 0;     // 0: Script Editor (default), 1: Code, 2: Zed
    bool gizmosInLevel = true, gizmosInGame = false;
    float gizmoOpacity = .9f, gizmoSize = 36.f; // Screen-space pixels, independent of owner scale.
    float scrollZoomSpeed = 1.f;
    float raycastThickness = 2.f; // viewport pixels; editor gizmo only
    int maxFps = 0;               // legacy persisted field; editor pacing is fixed at 60 Hz
    int autosaveSeconds = 120;    // zero disables autosave
    GridSettings grid;
    std::string error;
    std::filesystem::path file() const {
        const char* pref = SDL_GetPrefPath("LegacyEngine", "Editor");
        return pref ? std::filesystem::path(pref) / "settings.txt" : std::filesystem::path{};
    }
    EditorSettings() {
        auto path = file();
        if (!path.empty()) {
            std::ifstream in(path);
            in >> external;
            if (!(in >> theme)) {
                theme = 0;
            }
            // Versioned IDs keep removed palettes from selecting an unrelated preset.
            theme = theme >= 100 && theme < 100 + editorThemeCount ? theme - 100 : 0;
            if (!(in >> alwaysShowColliders)) {
                alwaysShowColliders = false;
            }
        }
        {
            std::ifstream in(file());
            std::string ignored;
            std::getline(in, ignored);
            GridSettings loaded;
            if (in >> loaded.visible >> loaded.cells >> loaded.plane >> loaded.spacing >>
                    loaded.position.x >> loaded.position.y >> loaded.position.z >> loaded.color.x >>
                    loaded.color.y >> loaded.color.z &&
                loaded.valid()) {
                grid = loaded;
            }
        }
        {
            std::ifstream in(file());
            std::string line;
            std::getline(in, line);
            std::getline(in, line);
            int delay;
            if (in >> delay) {
                autosaveSeconds = std::clamp(delay, 0, 3600);
            }
        }
        {
            std::ifstream in(file());
            std::string line;
            for (int i = 0; i < 3; ++i) {
                std::getline(in, line);
            }
            float thickness;
            int fps;
            if (in >> thickness && std::isfinite(thickness)) {
                raycastThickness = std::clamp(thickness, 1.f, 8.f);
            }
            if (in >> fps) {
                maxFps = std::clamp(fps, 0, 240);
            }
            float zoom;
            if (in >> zoom && std::isfinite(zoom)) {
                scrollZoomSpeed = std::clamp(zoom, .1f, 5.f);
            }
            int editor;
            if (in >> editor) {
                externalEditor = std::clamp(editor, 0, 1);
            }
            int picker;
            if (in >> picker) {
                filePicker = std::clamp(picker, 0, 1);
            }
        }
        {
            std::ifstream in(file());
            std::string line;
            for (int i = 0; i < 4; ++i) {
                std::getline(in, line);
            }
            int selected = 0;
            if (in >> selected) {
                codeEditor = std::clamp(selected, 0, 2);
            }
        }
        {
            std::ifstream in(file());
            std::string line;
            for (int i = 0; i < 5; ++i) {
                std::getline(in, line);
            }
            bool enabled;
            if (in >> enabled) {
                gpuInstancing = enabled;
            }
        }
        {
            std::ifstream in(file());
            std::string line;
            for (int i = 0; i < 6; ++i) {
                std::getline(in, line);
            }
            bool level = true, game = false;
            float opacity = .9f, size = 36.f;
            if (in >> level >> game >> opacity >> size && std::isfinite(opacity) &&
                std::isfinite(size)) {
                gizmosInLevel = level;
                gizmosInGame = game;
                gizmoOpacity = std::clamp(opacity, 0.f, 1.f);
                gizmoSize = std::clamp(size, 8.f, 128.f);
            }
        }
        {
            std::ifstream in(themePreference());
            in >> std::quoted(customTheme);
        }
        if (ImGui::GetCurrentContext()) {
            applyEditorPalette(theme);
            if (!customTheme.empty()) {
                try {
                    ImGui::GetStyle() = EditorThemes::parse(customTheme);
                } catch (const std::exception& e) {
                    themeErrors = e.what();
                }
            }
        }
    }
    std::string signature() const {
        std::ostringstream out;
        out.precision(9);
        out << scrollZoomSpeed << ':' << raycastThickness << ':' << maxFps << ':' << autosaveSeconds
            << ':' << codeEditor << ':' << filePicker << ':' << externalEditor << ':' << external
            << theme << customTheme << alwaysShowColliders << grid.visible << ':' << grid.cells
            << ':' << grid.plane << ':' << grid.spacing << ':' << grid.position.x << ':'
            << grid.position.y << ':' << grid.position.z << ':' << grid.color.x << ':'
            << grid.color.y << ':' << grid.color.z << gpuInstancing << ':' << gizmosInLevel << ':'
            << gizmosInGame << ':' << gizmoOpacity << ':' << gizmoSize;
        return out.str();
    }
    void save() {
        auto path = file();
        if (!path.empty()) {
            std::ofstream out(path);
            out << external << ' ' << (100 + theme) << ' ' << alwaysShowColliders << '\n'
                << grid.visible << ' ' << grid.cells << ' ' << grid.plane << ' ' << grid.spacing
                << ' ' << grid.position.x << ' ' << grid.position.y << ' ' << grid.position.z << ' '
                << grid.color.x << ' ' << grid.color.y << ' ' << grid.color.z << '\n'
                << autosaveSeconds << '\n'
                << raycastThickness << ' ' << maxFps << ' ' << scrollZoomSpeed << ' '
                << externalEditor << ' ' << filePicker << '\n'
                << codeEditor << '\n'
                << gpuInstancing << '\n'
                << gizmosInLevel << ' ' << gizmosInGame << ' ' << gizmoOpacity << ' ' << gizmoSize;
            std::ofstream selected(themePreference());
            selected << std::quoted(customTheme);
        }
    }

    void draw(const std::filesystem::path& root) {
        if (!visible) {
            themesVisible = false;
            return;
        }
        if (!themesVisible || themeRoot != root) {
            refreshThemes(root);
        }
        themesVisible = true;
        const auto area = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSize(ImVec2(std::min(540.0f, area.x), std::min(560.0f, area.y)),
                                 ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(std::min(360.0f, area.x), std::min(380.0f, area.y)), area);
        if (ImGui::Begin("Editor Settings", &visible, ImGuiWindowFlags_NoDocking)) {
            ImGui::SetNextItemWidth(-120);
            const char* builtin = editorThemeNames;
            for (int i = 0; i < theme; ++i) {
                builtin += std::strlen(builtin) + 1;
            }
            std::string preview =
                customTheme.empty() ? builtin : std::filesystem::path(customTheme).stem().string();
            for (const auto& t : customThemes) {
                if (t.path.string() == customTheme) {
                    preview = t.label;
                }
            }
            if (ImGui::BeginCombo("Theme", preview.c_str())) {
                const char* name = editorThemeNames;
                for (int i = 0; i < editorThemeCount; ++i) {
                    if (ImGui::Selectable(name, customTheme.empty() && theme == i)) {
                        customTheme.clear();
                        theme = i;
                        applyEditorPalette(theme);
                        save();
                    }
                    name += std::strlen(name) + 1;
                }
                for (const auto& t : customThemes) {
                    ImGui::PushID(t.path.string().c_str());
                    if (ImGui::Selectable(t.label.c_str(), customTheme == t.path.string())) {
                        customTheme = t.path.string();
                        ImGui::GetStyle() = t.style;
                        save();
                    }
                    if (ImGui::IsItemHovered()) {
                        ImGui::SetTooltip("%s", t.path.string().c_str());
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (ImGui::Button("Refresh themes")) {
                refreshThemes(root);
            }
            editorHelp(
                "Custom themes: .toml files in Themes/ beside the working directory or inside the project. Reopen settings or refresh after editing.");
            if (!themeErrors.empty()) {
                ImGui::TextWrapped("%s", themeErrors.c_str());
            }
            if (EditorValues::Checkbox("GPU instancing", &gpuInstancing)) {
                save();
            }
            ImGui::TextDisabled("Editor views only; compatible opaque meshes batch automatically.");
            if (EditorValues::Checkbox("Always Show Colliders", &alwaysShowColliders)) {
                save();
            }
            if (EditorValues::SliderFloat(
                    "Raycast line thickness", &raycastThickness, 1, 8, "%.1f px")) {
                save();
            }
            if (EditorValues::InputInt("Autosave delay (seconds)", &autosaveSeconds)) {
                autosaveSeconds = std::clamp(autosaveSeconds, 0, 3600);
                save();
            }
            ImGui::TextDisabled(
                "0 disables autosave. Only previously saved projects are autosaved.");
            ImGui::SeparatorText("Component Gizmo Icons");
            bool gizmoChanged = EditorValues::Checkbox("Show icons in Level", &gizmosInLevel);
            gizmoChanged |= EditorValues::Checkbox("Show icons in Game", &gizmosInGame);
            gizmoChanged |= EditorValues::SliderFloat("Icon opacity", &gizmoOpacity, 0, 1, "%.2f");
            gizmoChanged |= EditorValues::SliderFloat("Icon size", &gizmoSize, 8, 128, "%.0f px");
            if (gizmoChanged) {
                save();
            }
            editorHelp(
                "Editor-only screen-space icons. Game includes the docked and detached editor Game views, not exported players. Empty parents inherit the first supported descendant at that component's world position. Overlapping copies of the same inherited icon are coalesced. Range, frustum and transform handles are separate controls.");
            ImGui::SeparatorText("Scene Grid");
            auto next = grid;
            bool changed = EditorValues::Checkbox("Show grid", &next.visible);
            changed |= EditorValues::Combo("Plane", &next.plane, "XZ\0XY\0YZ\0");
            changed |= ImGui::DragInt("Cells", &next.cells, 1, 2, 512);
            changed |= EditorValues::DragFloat("Spacing", &next.spacing, .05f, .01f, 1000);
            changed |= ImGui::DragFloat3("Grid position (X/Y/Z)", &next.position.x, .05f);
            changed |= EditorValues::ColorEdit3("Grid color", &next.color.x);
            if (changed && next.valid()) {
                grid = next;
                save();
            }
            if (!error.empty()) {
                ImGui::TextWrapped("%s", error.c_str());
            }
        }
        ImGui::End();
    }
};
