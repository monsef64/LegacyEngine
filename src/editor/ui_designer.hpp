#pragma once

#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "ui/gameplay_ui_renderer.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>

class GameplayUIDesigner {
    static constexpr std::size_t maxElements_ = gameplayUIMaxElements;
    Entity canvas_{};
    std::uint32_t selectedElement_ = UINT32_MAX;
    std::uint32_t draggingElement_ = UINT32_MAX;

    static const char* typeName(GameplayUIType type) {
        switch (type) {
        case GameplayUIType::Panel:
            return "Panel";
        case GameplayUIType::Text:
            return "Text";
        case GameplayUIType::Button:
            return "Button";
        case GameplayUIType::Checkbox:
            return "Checkbox";
        case GameplayUIType::Slider:
            return "Slider";
        }
        return "Unknown";
    }
    static const char* anchorName(GameplayUIAnchor anchor) {
        switch (anchor) {
        case GameplayUIAnchor::LeftTop:
            return "Left top";
        case GameplayUIAnchor::LeftMiddle:
            return "Left middle";
        case GameplayUIAnchor::LeftBottom:
            return "Left bottom";
        case GameplayUIAnchor::MiddleTop:
            return "Middle top";
        case GameplayUIAnchor::Center:
            return "Center";
        case GameplayUIAnchor::MiddleBottom:
            return "Middle bottom";
        case GameplayUIAnchor::RightTop:
            return "Right top";
        case GameplayUIAnchor::RightMiddle:
            return "Right middle";
        case GameplayUIAnchor::RightBottom:
            return "Right bottom";
        }
        return "Unknown";
    }
    static const char* objectName(World& world, Entity entity) {
        if (const auto* name = world.tryGet<ObjectName>(entity); name && !name->value.empty()) {
            return name->value.c_str();
        }
        static thread_local std::string label;
        label = "Canvas " + std::to_string(unsigned(entity.index));
        return label.c_str();
    }
    static GameplayUIElement* element(GameplayUI& canvas, std::uint32_t id) {
        for (auto& value : canvas.elements) {
            if (value.id == id) {
                return &value;
            }
        }
        return nullptr;
    }
    static GameplayUIElement makeElement(GameplayUI& canvas, GameplayUIType type) {
        if (canvas.elements.size() >= maxElements_) {
            throw std::runtime_error("UI canvas element limit reached");
        }
        std::uint64_t next = 1;
        for (const auto& value : canvas.elements) {
            next = std::max(next, std::uint64_t(value.id) + 1);
        }
        if (next > UINT32_MAX) {
            throw std::runtime_error("UI element ID limit reached");
        }
        GameplayUIElement result;
        result.id = static_cast<std::uint32_t>(next);
        result.type = type;
        const auto suffix = std::to_string(canvas.elements.size() + 1);
        result.name = std::string(typeName(type)) + " " + suffix;
        result.text = type == GameplayUIType::Panel ? "" : result.name;
        result.x = 48.f + float((canvas.elements.size() % 6) * 24);
        result.y = 48.f + float((canvas.elements.size() % 6) * 20);
        switch (type) {
        case GameplayUIType::Panel:
            result.width = 320;
            result.height = 180;
            result.color = {0.05f, 0.08f, 0.13f, 0.85f};
            result.blocksInput = false;
            result.clickEvent.clear();
            result.changeEvent.clear();
            break;
        case GameplayUIType::Text:
            result.width = 260;
            result.height = 42;
            result.color = {0, 0, 0, 0};
            result.blocksInput = false;
            result.clickEvent.clear();
            result.changeEvent.clear();
            break;
        case GameplayUIType::Button:
            break;
        case GameplayUIType::Checkbox:
            result.width = 240;
            result.checked = false;
            result.clickEvent = "ui.clicked";
            result.changeEvent = "ui.changed";
            break;
        case GameplayUIType::Slider:
            result.width = 260;
            result.height = 56;
            result.value = 0.5f;
            result.clickEvent = "ui.clicked";
            result.changeEvent = "ui.changed";
            break;
        }
        return result;
    }
    static void textInput(const char* label, std::string& value, std::size_t capacity) {
        std::vector<char> buffer(capacity + 1, '\0');
        const auto size = std::min(value.size(), capacity);
        std::memcpy(buffer.data(), value.data(), size);
        if (ImGui::InputText(label, buffer.data(), buffer.size())) {
            value.assign(buffer.data(), std::strlen(buffer.data()));
        }
    }
    static bool anchorGrid(GameplayUIElement& selected) {
        static constexpr GameplayUIAnchor grid[3][3]{{GameplayUIAnchor::LeftTop,
                                                       GameplayUIAnchor::MiddleTop,
                                                       GameplayUIAnchor::RightTop},
                                                      {GameplayUIAnchor::LeftMiddle,
                                                       GameplayUIAnchor::Center,
                                                       GameplayUIAnchor::RightMiddle},
                                                      {GameplayUIAnchor::LeftBottom,
                                                       GameplayUIAnchor::MiddleBottom,
                                                       GameplayUIAnchor::RightBottom}};
        static constexpr const char* labels[3][3]{{"LT", "MT", "RT"}, {"LM", "C", "RM"},
                                                  {"LB", "MB", "RB"}};
        bool changed = false;
        ImGui::TextUnformatted("Anchor / origin");
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                const auto value = grid[row][col];
                ImGui::PushID(row * 3 + col);
                if (selected.anchor == value) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.16f, .46f, .66f, 1));
                }
                if (ImGui::Button(labels[row][col], ImVec2(38, 28))) {
                    selected.anchor = value;
                    changed = true;
                }
                if (selected.anchor == value) {
                    ImGui::PopStyleColor();
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", anchorName(value));
                }
                ImGui::PopID();
                if (col != 2) {
                    ImGui::SameLine();
                }
            }
        }
        return changed;
    }
    static void paletteItem(GameplayUIType type, GameplayUI& canvas, std::uint32_t& selected) {
        ImGui::PushID(static_cast<int>(type));
        if (ImGui::Button(typeName(type), ImVec2(-1, 32))) {
            auto value = makeElement(canvas, type);
            selected = value.id;
            canvas.elements.push_back(std::move(value));
        }
        const int payloadType = static_cast<int>(type);
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("LEGACY_GAMEPLAY_UI_ELEMENT", &payloadType, sizeof(payloadType));
            ImGui::Text("Add %s", typeName(type));
            ImGui::EndDragDropSource();
        }
        ImGui::PopID();
    }
    static void drawProperties(GameplayUIElement& value) {
        ImGui::Text("%s  |  ID %u", typeName(value.type), value.id);
        ImGui::Separator();
        textInput("Name", value.name, 128);
        textInput("Text", value.text, 4096);
        static constexpr const char* types[]{"Panel", "Text", "Button", "Checkbox", "Slider"};
        int type = static_cast<int>(value.type);
        if (ImGui::Combo("Element type", &type, types, IM_ARRAYSIZE(types))) {
            value.type = static_cast<GameplayUIType>(std::clamp(type, 0, 4));
        }
        anchorGrid(value);
        ImGui::DragFloat("Position X", &value.x, 1.f, -8192.f, 8192.f, "%.1f");
        ImGui::DragFloat("Position Y", &value.y, 1.f, -8192.f, 8192.f, "%.1f");
        ImGui::DragFloat("Width", &value.width, 1.f, 1.f, 8192.f, "%.1f");
        ImGui::DragFloat("Height", &value.height, 1.f, 1.f, 8192.f, "%.1f");
        ImGui::DragFloat("Font size", &value.fontSize, .25f, 8.f, 256.f, "%.1f px");
        ImGui::ColorEdit4("Fill color", &value.color.r, ImGuiColorEditFlags_AlphaBar);
        ImGui::ColorEdit4("Text color", &value.textColor.r, ImGuiColorEditFlags_AlphaBar);
        textInput("Background image path", value.imagePath, 512);
        ImGui::TextDisabled("Path is relative to the project Assets folder.");
        ImGui::Checkbox("Visible", &value.visible);
        ImGui::Checkbox("Enabled", &value.enabled);
        ImGui::Checkbox("Blocks game input", &value.blocksInput);
        if (value.type == GameplayUIType::Checkbox) {
            ImGui::Checkbox("Checked", &value.checked);
        }
        if (value.type == GameplayUIType::Slider) {
            ImGui::DragFloat("Minimum", &value.minimum, .01f, -1000000.f, 1000000.f, "%.3f");
            ImGui::DragFloat("Maximum", &value.maximum, .01f, -1000000.f, 1000000.f, "%.3f");
            if (value.maximum < value.minimum) {
                std::swap(value.maximum, value.minimum);
            }
            value.value = std::clamp(value.value, value.minimum, value.maximum);
            ImGui::DragFloat("Value", &value.value, .01f, value.minimum, value.maximum, "%.3f");
        }
        ImGui::SeparatorText("Built-in events / Luau");
        ImGui::TextWrapped("Scripts can subscribe with on(\"event.name\", function(id, name, value) ... end).");
        textInput("Click event", value.clickEvent, 128);
        textInput("Change event", value.changeEvent, 128);
        textInput("Enter event", value.enterEvent, 128);
        textInput("Leave event", value.leaveEvent, 128);
    }

  public:
    void draw(World& world,
              EditorHistory& history,
              bool canEdit,
              int gameWidth,
              int gameHeight,
              int screenWidth,
              int screenHeight) {
        if (!panelOpen[7]) {
            return;
        }
        if (!beginEditorPanel("UI Designer", 0, ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }
        std::vector<Entity> canvases;
        for (Entity entity : world.entities()) {
            if (world.has<GameplayUI>(entity)) {
                canvases.push_back(entity);
            }
        }
        if (canvases.empty()) {
            ImGui::TextWrapped("Create a screen-space UI canvas, then drag elements from the palette onto its 2D game canvas.");
            ImGui::BeginDisabled(!canEdit);
            if (ImGui::Button("Create UI Canvas", ImVec2(180, 34))) {
                const auto entity = world.create();
                std::string name = "UI Canvas";
                unsigned suffix = 2;
                auto nameUsed = [&](const std::string& candidate) {
                    for (Entity other : world.entities()) {
                        const auto* existing = world.tryGet<ObjectName>(other);
                        if (existing && existing->value == candidate) {
                            return true;
                        }
                    }
                    return false;
                };
                while (nameUsed(name)) {
                    name = "UI Canvas " + std::to_string(suffix++);
                }
                world.add(entity, ObjectName{name});
                world.add(entity, GameplayUI{});
                canvas_ = entity;
                selectedElement_ = UINT32_MAX;
                history.commit(world, {});
            }
            ImGui::EndDisabled();
            ImGui::End();
            return;
        }
        if (std::find(canvases.begin(), canvases.end(), canvas_) == canvases.end()) {
            canvas_ = canvases.front();
            selectedElement_ = UINT32_MAX;
        }
        ImGui::BeginDisabled(!canEdit);
        if (ImGui::BeginCombo("Canvas", objectName(world, canvas_))) {
            for (const auto entity : canvases) {
                const bool selected = entity == canvas_;
                ImGui::PushID(entity.index);
                if (ImGui::Selectable(objectName(world, entity), selected)) {
                    canvas_ = entity;
                    selectedElement_ = UINT32_MAX;
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("New canvas")) {
            const auto entity = world.create();
            std::string name = "UI Canvas";
            unsigned suffix = 2;
            auto nameUsed = [&](const std::string& candidate) {
                for (Entity other : world.entities()) {
                    const auto* existing = world.tryGet<ObjectName>(other);
                    if (existing && existing->value == candidate) {
                        return true;
                    }
                }
                return false;
            };
            while (nameUsed(name)) {
                name = "UI Canvas " + std::to_string(suffix++);
            }
            world.add(entity, ObjectName{name});
            world.add(entity, GameplayUI{});
            canvas_ = entity;
            selectedElement_ = UINT32_MAX;
        }
        ImGui::EndDisabled();

        auto* document = world.tryGet<GameplayUI>(canvas_);
        if (!document) {
            ImGui::End();
            return;
        }
        ImGui::Separator();
        ImGui::BeginDisabled(!canEdit);
        if (ImGui::RadioButton("2D Mode", document->editor2D)) {
            document->editor2D = true;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("3D Mode", !document->editor2D)) {
            document->editor2D = false;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(94);
        ImGui::InputInt("Width", &document->width, 0, 0);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(94);
        ImGui::InputInt("Height", &document->height, 0, 0);
        document->width = std::clamp(document->width, 1, 8192);
        document->height = std::clamp(document->height, 1, 8192);
        ImGui::SameLine();
        if (ImGui::Button("Match Game") && gameWidth > 0 && gameHeight > 0) {
            document->width = std::clamp(gameWidth, 1, 8192);
            document->height = std::clamp(gameHeight, 1, 8192);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Use the current Game view / separate Game window resolution");
        }
        ImGui::SameLine();
        if (ImGui::Button("Match Screen") && screenWidth > 0 && screenHeight > 0) {
            document->width = std::clamp(screenWidth, 1, 8192);
            document->height = std::clamp(screenHeight, 1, 8192);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Use the editor display resolution");
        }
        ImGui::EndDisabled();

        if (!document->editor2D) {
            ImGui::Separator();
            ImGui::TextWrapped("The UI canvas is hidden in the editor's 3D mode. Switch to 2D Mode to arrange and edit screen-space UI. The game still renders this UI in either editor mode.");
            ImGui::End();
            return;
        }

        ImGui::Separator();
        const float paletteWidth = 132.f;
        const float inspectorWidth = std::clamp(ImGui::GetContentRegionAvail().x * .28f, 220.f, 330.f);
        ImGui::BeginChild("UIElementPalette", ImVec2(paletteWidth, 0), ImGuiChildFlags_Borders);
        ImGui::TextUnformatted("Elements");
        ImGui::TextDisabled("Drag onto canvas");
        ImGui::Separator();
        ImGui::BeginDisabled(!canEdit || document->elements.size() >= maxElements_);
        paletteItem(GameplayUIType::Panel, *document, selectedElement_);
        paletteItem(GameplayUIType::Text, *document, selectedElement_);
        paletteItem(GameplayUIType::Button, *document, selectedElement_);
        paletteItem(GameplayUIType::Checkbox, *document, selectedElement_);
        paletteItem(GameplayUIType::Slider, *document, selectedElement_);
        ImGui::EndDisabled();
        if (document->elements.size() >= maxElements_) {
            ImGui::TextDisabled("%zu element limit reached", maxElements_);
        }
        ImGui::EndChild();
        ImGui::SameLine();

        ImGui::BeginChild("UIGameCanvas", ImVec2(0, 0), ImGuiChildFlags_Borders);
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const float fit = std::max(.01f,
                                   std::min(available.x / std::max(1, document->width),
                                            available.y / std::max(1, document->height)));
        const ImVec2 canvasSize(document->width * fit, document->height * fit);
        const ImVec2 canvasOrigin(ImGui::GetCursorScreenPos().x +
                                      std::max(0.f, (available.x - canvasSize.x) * .5f),
                                  ImGui::GetCursorScreenPos().y +
                                      std::max(0.f, (available.y - canvasSize.y) * .5f));
        ImGui::SetCursorScreenPos(canvasOrigin);
        ImGui::InvisibleButton("##CanvasDropAndSelect", canvasSize, ImGuiButtonFlags_MouseButtonLeft);
        const bool canvasHovered = ImGui::IsItemHovered();
        const bool canvasActive = ImGui::IsItemActive();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(canvasOrigin, ImVec2(canvasOrigin.x + canvasSize.x,
                                               canvasOrigin.y + canvasSize.y), true);
        draw->AddRectFilled(canvasOrigin,
                            ImVec2(canvasOrigin.x + canvasSize.x, canvasOrigin.y + canvasSize.y),
                            IM_COL32(18, 23, 32, 255),
                            3.f);
        draw->AddRect(canvasOrigin,
                      ImVec2(canvasOrigin.x + canvasSize.x, canvasOrigin.y + canvasSize.y),
                      IM_COL32(110, 130, 155, 255),
                      3.f);
        if (fit >= .18f) {
            const float gridX = 50.f * fit, gridY = 50.f * fit;
            for (float x = canvasOrigin.x + gridX; x < canvasOrigin.x + canvasSize.x; x += gridX) {
                draw->AddLine(ImVec2(x, canvasOrigin.y),
                              ImVec2(x, canvasOrigin.y + canvasSize.y),
                              IM_COL32(255, 255, 255, 11));
            }
            for (float y = canvasOrigin.y + gridY; y < canvasOrigin.y + canvasSize.y; y += gridY) {
                draw->AddLine(ImVec2(canvasOrigin.x, y),
                              ImVec2(canvasOrigin.x + canvasSize.x, y),
                              IM_COL32(255, 255, 255, 11));
            }
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const auto* payload = ImGui::AcceptDragDropPayload("LEGACY_GAMEPLAY_UI_ELEMENT")) {
                if (payload->DataSize == sizeof(int) && canEdit &&
                    document->elements.size() < maxElements_) {
                    const int rawType = *static_cast<const int*>(payload->Data);
                    if (rawType >= 0 && rawType <= 4) {
                        auto value = makeElement(*document, static_cast<GameplayUIType>(rawType));
                        value.x = std::clamp((mouse.x - canvasOrigin.x) / fit, -8192.f, 8192.f);
                        value.y = std::clamp((mouse.y - canvasOrigin.y) / fit, -8192.f, 8192.f);
                        selectedElement_ = value.id;
                        document->elements.push_back(std::move(value));
                    }
                }
            }
            ImGui::EndDragDropTarget();
        }
        if (canvasHovered && ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            GameplayUIElement* hit = nullptr;
            for (auto value = document->elements.rbegin(); value != document->elements.rend(); ++value) {
                if (!value->visible) {
                    continue;
                }
                const auto bounds = GameplayUIRuntime::rect(*document,
                                                            *value,
                                                            canvasSize.x,
                                                            canvasSize.y,
                                                            canvasOrigin.x,
                                                            canvasOrigin.y,
                                                            fit,
                                                            fit);
                if (bounds.contains(mouse.x, mouse.y)) {
                    hit = &*value;
                    break;
                }
            }
            selectedElement_ = hit ? hit->id : UINT32_MAX;
            draggingElement_ = hit && canEdit ? hit->id : UINT32_MAX;
        }
        if (canvasActive && canEdit && draggingElement_ != UINT32_MAX &&
            ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            if (auto* moving = element(*document, draggingElement_)) {
                moving->x += ImGui::GetIO().MouseDelta.x / fit;
                moving->y += ImGui::GetIO().MouseDelta.y / fit;
            }
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            draggingElement_ = UINT32_MAX;
        }
        for (const auto& value : document->elements) {
            if (!value.visible) {
                continue;
            }
            const auto bounds = GameplayUIRuntime::rect(*document,
                                                        value,
                                                        canvasSize.x,
                                                        canvasSize.y,
                                                        canvasOrigin.x,
                                                        canvasOrigin.y,
                                                        fit,
                                                        fit);
            const bool selected = value.id == selectedElement_;
            GameplayUIRuntime::drawElement(*draw,
                                           value,
                                           bounds,
                                           fit,
                                           fit,
                                           canvasHovered && bounds.contains(mouse.x, mouse.y),
                                           selected);
            if (selected) {
                const ImVec2 anchor((value.anchor == GameplayUIAnchor::LeftTop ||
                                     value.anchor == GameplayUIAnchor::LeftMiddle ||
                                     value.anchor == GameplayUIAnchor::LeftBottom)
                                        ? bounds.x
                                        : (value.anchor == GameplayUIAnchor::RightTop ||
                                           value.anchor == GameplayUIAnchor::RightMiddle ||
                                           value.anchor == GameplayUIAnchor::RightBottom)
                                              ? bounds.x + bounds.width
                                              : bounds.x + bounds.width * .5f,
                                    (value.anchor == GameplayUIAnchor::LeftTop ||
                                     value.anchor == GameplayUIAnchor::MiddleTop ||
                                     value.anchor == GameplayUIAnchor::RightTop)
                                        ? bounds.y
                                        : (value.anchor == GameplayUIAnchor::LeftBottom ||
                                           value.anchor == GameplayUIAnchor::MiddleBottom ||
                                           value.anchor == GameplayUIAnchor::RightBottom)
                                              ? bounds.y + bounds.height
                                              : bounds.y + bounds.height * .5f);
                draw->AddCircleFilled(anchor, 3.5f, IM_COL32(120, 230, 255, 255));
            }
        }
        draw->PopClipRect();
        ImGui::EndChild();
        ImGui::SameLine();

        ImGui::BeginChild("UIElementInspector", ImVec2(inspectorWidth, 0), ImGuiChildFlags_Borders);
        ImGui::TextUnformatted("Canvas hierarchy");
        ImGui::BeginChild("UIElementList", ImVec2(0, 168), ImGuiChildFlags_Borders);
        for (const auto& value : document->elements) {
            ImGui::PushID(static_cast<int>(value.id));
            const std::string label = std::string(typeName(value.type)) + "  " + value.name;
            if (ImGui::Selectable(label.c_str(), selectedElement_ == value.id)) {
                selectedElement_ = value.id;
            }
            if (!value.visible) {
                ImGui::SameLine();
                ImGui::TextDisabled("hidden");
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::BeginDisabled(!canEdit || selectedElement_ == UINT32_MAX ||
                             document->elements.size() >= maxElements_);
        if (ImGui::Button("Duplicate")) {
            if (auto* current = element(*document, selectedElement_)) {
                auto copy = *current;
                copy.id = makeElement(*document, current->type).id;
                copy.name += " Copy";
                copy.x += 20.f;
                copy.y += 20.f;
                selectedElement_ = copy.id;
                document->elements.push_back(std::move(copy));
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!canEdit || selectedElement_ == UINT32_MAX);
        if (ImGui::Button("Delete")) {
            document->elements.erase(std::remove_if(document->elements.begin(),
                                                    document->elements.end(),
                                                    [&](const auto& value) {
                                                        return value.id == selectedElement_;
                                                    }),
                                     document->elements.end());
            selectedElement_ = UINT32_MAX;
            draggingElement_ = UINT32_MAX;
        }
        ImGui::EndDisabled();
        ImGui::Separator();
        if (auto* current = element(*document, selectedElement_)) {
            ImGui::BeginDisabled(!canEdit);
            drawProperties(*current);
            ImGui::EndDisabled();
        } else {
            ImGui::TextDisabled("Select an element on the canvas or in the hierarchy.");
        }
        ImGui::EndChild();
        ImGui::EndDisabled();
        ImGui::End();
        (void)history;
    }
};
