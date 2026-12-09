#pragma once
#include "assets/assets.hpp"
#include "editor/editor_help.hpp"
#include "input/input.hpp"
#include "project/input_settings_io.hpp"
#include "project/json_io.hpp"
#include <fstream>
#include <imgui.h>
#include <iomanip>
struct InputSettings {
    bool visible = false;
    std::string waiting, error;
    char name[129]{};
    int waitingSlot = 0;
    std::filesystem::path root;
    static std::filesystem::path settingsPath(const AssetManager& assets) {
        return InputBindings::path(assets);
    }

    void load(const AssetManager& assets, InputState& input) {
        if (root == assets.root) {
            return;
        }
        input.clear();
        root = assets.root;
        input.buttons.clear();
        input.alternatives.clear();
        waiting.clear();
        error.clear();
        try {
            for (const auto& [label, slots] : InputBindings::load(assets)) {
                input.buttons[label] = slots[0];
                input.alternatives[label] = {slots[1], slots[2]};
            }
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    void save(const AssetManager& assets, const InputState& input) {
        try {
            InputBindings::Bindings bindings;
            for (const auto& pair : input.buttons) {
                bindings[pair.first] = {input.binding(pair.first, 0),
                                        input.binding(pair.first, 1),
                                        input.binding(pair.first, 2)};
            }
            InputBindings::save(assets, bindings);
            error.clear();
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    bool capture(const SDL_Event& e, const AssetManager& assets, InputState& input) {
        if (waiting.empty()) {
            return false;
        }
        int code = -1;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                waiting.clear();
                input.clear();
                return true;
            }
            if (e.key.scancode != SDL_SCANCODE_UNKNOWN) {
                code = e.key.scancode;
            }
        }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button > 0 && e.button.button < 9) {
            code = InputState::mouseCode + e.button.button;
        }
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            e.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            code = InputState::gamepadCode + e.gbutton.button;
        }
        if (code >= 0) {
            input.bind(waiting, waitingSlot, code);
            save(assets, input);
            waiting.clear();
            input.clear();
            return true;
        }
        return e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP ||
               e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
    }
    static std::string label(int code) {
        return InputBindings::label(code);
    }
    void draw(const AssetManager& assets, InputState& input, bool editable) {
        load(assets, input);
        if (!visible) {
            waiting.clear();
            return;
        }
        ImGui::SetNextWindowSize(ImVec2(740, 420), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Input Settings", &visible, ImGuiWindowFlags_NoDocking)) {
            editorHelp(
                "Each action has three alternative bindings. Click a slot and press a keyboard key, mouse button or gamepad button. Escape cancels. Right-click a slot to clear it.");
            ImGui::BeginDisabled(!editable || !waiting.empty());
            ImGui::InputText("New button name", name, sizeof(name));
            ImGui::SameLine();
            if (ImGui::Button("Add mapping") && name[0] && input.buttons.size() < 256) {
                if (!input.buttons.count(name)) {
                    input.buttons[name] = 0;
                    save(assets, input);
                    name[0] = 0;
                } else {
                    error = "A mapping with that name already exists";
                }
            }
            std::string remove, renameFrom, renameTo;
            if (ImGui::BeginTable("Mappings",
                                  5,
                                  ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg |
                                      ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableSetupColumn("Button name");
                ImGui::TableSetupColumn("Binding 1");
                ImGui::TableSetupColumn("Binding 2");
                ImGui::TableSetupColumn("Binding 3");
                ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 65);
                ImGui::TableHeadersRow();
                for (const auto& pair : input.buttons) {
                    ImGui::PushID(pair.first.c_str());
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    char renamed[129];
                    std::snprintf(renamed, sizeof(renamed), "%s", pair.first.c_str());
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::InputText("##Name",
                                         renamed,
                                         sizeof(renamed),
                                         ImGuiInputTextFlags_EnterReturnsTrue) &&
                        renamed[0]) {
                        renameFrom = pair.first;
                        renameTo = renamed;
                    }
                    for (int slot = 0; slot < 3; ++slot) {
                        ImGui::TableNextColumn();
                        ImGui::PushID(slot);
                        if (ImGui::Button(label(input.binding(pair.first, slot)).c_str(),
                                          ImVec2(-1, 0))) {
                            waiting = pair.first;
                            waitingSlot = slot;
                        }
                        if (ImGui::BeginPopupContextItem("Binding actions")) {
                            if (ImGui::MenuItem("Clear binding")) {
                                input.bind(pair.first, slot, 0);
                                save(assets, input);
                            }
                            ImGui::EndPopup();
                        }
                        ImGui::PopID();
                    }
                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton("Remove")) {
                        remove = pair.first;
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            if (!remove.empty()) {
                input.buttons.erase(remove);
                input.alternatives.erase(remove);
                save(assets, input);
            }
            if (!renameFrom.empty() && renameTo != renameFrom) {
                if (input.buttons.count(renameTo)) {
                    error = "A mapping with that name already exists";
                } else {
                    auto slots = input.alternatives[renameFrom];
                    input.buttons[renameTo] = input.buttons[renameFrom];
                    input.alternatives[renameTo] = slots;
                    input.buttons.erase(renameFrom);
                    input.alternatives.erase(renameFrom);
                    save(assets, input);
                }
            }
            ImGui::EndDisabled();
            if (!waiting.empty()) {
                ImGui::Text("Press a key, mouse or gamepad button for '%s', slot %d...",
                            waiting.c_str(),
                            waitingSlot + 1);
                if (ImGui::Button("Cancel capture")) {
                    waiting.clear();
                }
            }
            if (!error.empty()) {
                ImGui::TextWrapped("%s", error.c_str());
            }
        }
        ImGui::End();
        if (!visible) {
            waiting.clear();
        }
    }
};
