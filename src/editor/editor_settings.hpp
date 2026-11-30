#pragma once
#include "editor/editor_palette.hpp"
#include "editor/value_context.hpp"
#include "platform/file_picker_settings.hpp"
#include "scene/editor_grid.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <imgui.h>
#include <sstream>
struct EditorSettings {
    bool external = false, visible = false, alwaysShowColliders = false, gpuInstancing = true;
    int theme = 0;
    int filePicker = 0;     // 0: Zenity/native (default), 1: ImGui
    int externalEditor = 0; // Legacy serialized slot; retained for compatibility.
    int codeEditor = 0;     // 0: Integrated Editor (default), 1: Code, 2: Zed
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
            theme = std::clamp(theme, 0, 3);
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
        FilePickerSettings::backend = filePicker;
        if (ImGui::GetCurrentContext()) {
            applyEditorPalette(theme);
        }
    }
    std::string signature() const {
        std::ostringstream out;
        out.precision(9);
        out << scrollZoomSpeed << ':' << raycastThickness << ':' << maxFps << ':' << autosaveSeconds
            << ':' << codeEditor << ':' << filePicker << ':' << externalEditor << ':' << external
            << theme << alwaysShowColliders << grid.visible << ':' << grid.cells << ':'
            << grid.plane << ':' << grid.spacing << ':' << grid.position.x << ':' << grid.position.y
            << ':' << grid.position.z << ':' << grid.color.x << ':' << grid.color.y << ':'
            << grid.color.z << gpuInstancing;
        return out.str();
    }
    void save() {
        FilePickerSettings::backend = filePicker;
        auto path = file();
        if (!path.empty()) {
            std::ofstream out(path);
            out << external << ' ' << theme << ' ' << alwaysShowColliders << '\n'
                << grid.visible << ' ' << grid.cells << ' ' << grid.plane << ' ' << grid.spacing
                << ' ' << grid.position.x << ' ' << grid.position.y << ' ' << grid.position.z << ' '
                << grid.color.x << ' ' << grid.color.y << ' ' << grid.color.z << '\n'
                << autosaveSeconds << '\n'
                << raycastThickness << ' ' << maxFps << ' ' << scrollZoomSpeed << ' '
                << externalEditor << ' ' << filePicker << '\n'
                << codeEditor << '\n'
                << gpuInstancing;
        }
    }

    void draw(const std::filesystem::path&) {
        if (!visible) {
            return;
        }
        const auto area = ImGui::GetMainViewport()->WorkSize;
        ImGui::SetNextWindowSize(ImVec2(std::min(540.0f, area.x), std::min(560.0f, area.y)),
                                 ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(std::min(360.0f, area.x), std::min(380.0f, area.y)), area);
        if (ImGui::Begin("Editor Settings", &visible, ImGuiWindowFlags_NoDocking)) {
            ImGui::SetNextItemWidth(-120);
            if (EditorValues::Combo(
                    "Theme", &theme, "Legacy Dark\0Grey\0Classic Light\0Classic Dark\0")) {
                applyEditorPalette(theme);
                save();
            }
            if (EditorValues::Combo("Code editor", &codeEditor, "Integrated Editor\0Code\0Zed\0")) {
                save();
            }
            if (EditorValues::Combo("File picker", &filePicker, "Zenity\0ImGui\0")) {
                save();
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
