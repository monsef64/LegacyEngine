#pragma once

#include "core/components.hpp"
#include "scripting/luau_vm.hpp"
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

struct GameplayUIRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + width && py < y + height;
    }
};

struct GameplayUIElementRef {
    Entity canvas{};
    std::uint32_t element = 0;
    bool valid() const {
        return canvas != Entity{};
    }
};

inline bool operator==(GameplayUIElementRef a, GameplayUIElementRef b) {
    return a.canvas == b.canvas && a.element == b.element;
}
inline bool operator!=(GameplayUIElementRef a, GameplayUIElementRef b) {
    return !(a == b);
}

class GameplayUIRuntime {
    GameplayUIElementRef hovered_, pressed_;

    struct CanvasRef {
        Entity entity;
        GameplayUI* canvas;
    };
    static std::vector<CanvasRef> canvases(World& world) {
        std::vector<CanvasRef> result;
        world.each<GameplayUI>([&](Entity entity, GameplayUI& canvas) {
            result.push_back({entity, &canvas});
        });
        return result;
    }
    static GameplayUIElement* find(GameplayUI* canvas, std::uint32_t id) {
        if (!canvas) {
            return nullptr;
        }
        for (auto& element : canvas->elements) {
            if (element.id == id) {
                return &element;
            }
        }
        return nullptr;
    }
    static const GameplayUIElement* find(const GameplayUI* canvas, std::uint32_t id) {
        if (!canvas) {
            return nullptr;
        }
        for (const auto& element : canvas->elements) {
            if (element.id == id) {
                return &element;
            }
        }
        return nullptr;
    }
    static bool interactive(const GameplayUIElement& element) {
        return element.type == GameplayUIType::Button ||
               element.type == GameplayUIType::Checkbox ||
               element.type == GameplayUIType::Slider;
    }
    static ImU32 color(const GameplayUIColor& source, float multiplier = 1.f) {
        return ImGui::ColorConvertFloat4ToU32(
            ImVec4(std::clamp(source.r * multiplier, 0.f, 1.f),
                   std::clamp(source.g * multiplier, 0.f, 1.f),
                   std::clamp(source.b * multiplier, 0.f, 1.f),
                   std::clamp(source.a * multiplier, 0.f, 1.f)));
    }
    static void emit(const GameplayUIElement& element,
                     const std::string& eventName,
                     bool hasValue = false,
                     bool booleanValue = false,
                     double numberValue = 0.0) {
        if (eventName.empty()) {
            return;
        }
        std::vector<LuauVM::EventValue> values;
        values.emplace_back(double(element.id));
        values.emplace_back(element.name);
        if (hasValue) {
            if (element.type == GameplayUIType::Checkbox) {
                values.emplace_back(booleanValue);
            } else {
                values.emplace_back(numberValue);
            }
        }
        LuauVM::postEvent(eventName, std::move(values));
    }
    static GameplayUIElementRef hitTest(World& world,
                                        float x,
                                        float y,
                                        float targetWidth,
                                        float targetHeight) {
        auto docs = canvases(world);
        for (auto doc = docs.rbegin(); doc != docs.rend(); ++doc) {
            for (auto element = doc->canvas->elements.rbegin();
                 element != doc->canvas->elements.rend();
                 ++element) {
                if (!element->visible || !element->enabled || !element->blocksInput) {
                    continue;
                }
                if (rect(*doc->canvas, *element, targetWidth, targetHeight).contains(x, y)) {
                    return {doc->entity, element->id};
                }
            }
        }
        return {};
    }
    static GameplayUIElementRef interactiveHitTest(World& world,
                                                    float x,
                                                    float y,
                                                    float targetWidth,
                                                    float targetHeight) {
        auto docs = canvases(world);
        for (auto doc = docs.rbegin(); doc != docs.rend(); ++doc) {
            for (auto element = doc->canvas->elements.rbegin();
                 element != doc->canvas->elements.rend();
                 ++element) {
                if (!element->visible || !element->enabled) {
                    continue;
                }
                if (!rect(*doc->canvas, *element, targetWidth, targetHeight).contains(x, y)) {
                    continue;
                }
                if (interactive(*element)) {
                    return {doc->entity, element->id};
                }
                if (element->blocksInput) {
                    return {};
                }
            }
        }
        return {};
    }
    static void updateSlider(GameplayUI& canvas,
                             GameplayUIElement& element,
                             float mouseX,
                             float targetWidth,
                             float targetHeight) {
        const auto bounds = rect(canvas, element, targetWidth, targetHeight);
        const float left = bounds.x + std::min(12.f, bounds.width * .12f);
        const float right = bounds.x + bounds.width - std::min(12.f, bounds.width * .12f);
        const float t = right > left ? std::clamp((mouseX - left) / (right - left), 0.f, 1.f) : 0.f;
        element.value = element.minimum + (element.maximum - element.minimum) * t;
    }

  public:
    void reset() {
        hovered_ = {};
        pressed_ = {};
    }

    static GameplayUIRect rect(const GameplayUI& canvas,
                               const GameplayUIElement& element,
                               float targetWidth,
                               float targetHeight,
                               float originX = 0,
                               float originY = 0,
                               float scaleXOverride = -1,
                               float scaleYOverride = -1) {
        const float baseWidth = std::max(1, canvas.width);
        const float baseHeight = std::max(1, canvas.height);
        const float scaleX = scaleXOverride > 0 ? scaleXOverride : targetWidth / baseWidth;
        const float scaleY = scaleYOverride > 0 ? scaleYOverride : targetHeight / baseHeight;
        float anchorX = 0, anchorY = 0;
        switch (element.anchor) {
        case GameplayUIAnchor::LeftTop:
            break;
        case GameplayUIAnchor::LeftMiddle:
            anchorY = .5f;
            break;
        case GameplayUIAnchor::LeftBottom:
            anchorY = 1.f;
            break;
        case GameplayUIAnchor::MiddleTop:
            anchorX = .5f;
            break;
        case GameplayUIAnchor::Center:
            anchorX = anchorY = .5f;
            break;
        case GameplayUIAnchor::MiddleBottom:
            anchorX = .5f;
            anchorY = 1.f;
            break;
        case GameplayUIAnchor::RightTop:
            anchorX = 1.f;
            break;
        case GameplayUIAnchor::RightMiddle:
            anchorX = 1.f;
            anchorY = .5f;
            break;
        case GameplayUIAnchor::RightBottom:
            anchorX = anchorY = 1.f;
            break;
        }
        const float width = std::max(0.f, element.width), height = std::max(0.f, element.height);
        return {originX + (anchorX * baseWidth + element.x - anchorX * width) * scaleX,
                originY + (anchorY * baseHeight + element.y - anchorY * height) * scaleY,
                width * scaleX,
                height * scaleY};
    }

    // True when an enabled, input-blocking UI element (or an active UI press)
    // owns the pointer. The game uses this to avoid also picking 3D objects.
    bool capturesPointer(World& world,
                         float x,
                         float y,
                         float targetWidth,
                         float targetHeight,
                         bool inputEnabled) const {
        if (!inputEnabled) {
            return false;
        }
        if (pressed_.valid() && world.alive(pressed_.canvas)) {
            const auto* canvas = world.tryGet<GameplayUI>(pressed_.canvas);
            const auto* element = find(canvas, pressed_.element);
            if (element && element->visible && element->enabled) {
                return true;
            }
        }
        return hitTest(world, x, y, targetWidth, targetHeight).valid();
    }

    // Input is independent of drawing so gameplay interactions can be validated
    // without a renderer or OpenGL context. Coordinates use the target's space:
    // logical window units in the player, framebuffer pixels in the editor Game surface.
    void processInput(World& world,
                      float targetWidth,
                      float targetHeight,
                      float mouseX = -1,
                      float mouseY = -1,
                      bool inputEnabled = false,
                      bool mouseDown = false,
                      bool mousePressed = false,
                      bool mouseReleased = false,
                      bool emitEvents = false) {
        if (targetWidth <= 0 || targetHeight <= 0) {
            return;
        }
        if (inputEnabled) {
            const auto nextHovered = interactiveHitTest(world, mouseX, mouseY, targetWidth, targetHeight);
            if (emitEvents && nextHovered != hovered_) {
                if (hovered_.valid() && world.alive(hovered_.canvas)) {
                    if (const auto* previousCanvas = world.tryGet<GameplayUI>(hovered_.canvas)) {
                        if (const auto* previous = find(previousCanvas, hovered_.element)) {
                            emit(*previous, previous->leaveEvent);
                        }
                    }
                }
                if (nextHovered.valid()) {
                    if (auto* nextCanvas = world.tryGet<GameplayUI>(nextHovered.canvas)) {
                        if (auto* next = find(nextCanvas, nextHovered.element)) {
                            emit(*next, next->enterEvent);
                        }
                    }
                }
            }
            hovered_ = nextHovered;
            if (pressed_.valid() &&
                (!world.alive(pressed_.canvas) ||
                 !find(world.tryGet<GameplayUI>(pressed_.canvas), pressed_.element))) {
                pressed_ = {};
            }
            if (mousePressed) {
                pressed_ = nextHovered;
            }
            if (pressed_.valid() && mouseDown) {
                if (auto* canvas = world.tryGet<GameplayUI>(pressed_.canvas)) {
                    if (auto* element = find(canvas, pressed_.element);
                        element && element->type == GameplayUIType::Slider) {
                        const float old = element->value;
                        updateSlider(*canvas, *element, mouseX, targetWidth, targetHeight);
                        if (emitEvents && std::abs(old - element->value) > 0.0001f) {
                            emit(*element,
                                 element->changeEvent,
                                 true,
                                 false,
                                 element->value);
                        }
                    }
                }
            }
            if (mouseReleased) {
                if (pressed_.valid() && pressed_ == nextHovered && world.alive(pressed_.canvas)) {
                    if (auto* canvas = world.tryGet<GameplayUI>(pressed_.canvas)) {
                        if (auto* element = find(canvas, pressed_.element)) {
                            if (element->type == GameplayUIType::Checkbox) {
                                element->checked = !element->checked;
                                if (emitEvents) {
                                    emit(*element,
                                         element->changeEvent,
                                         true,
                                         element->checked,
                                         element->checked ? 1.0 : 0.0);
                                }
                            } else if (element->type == GameplayUIType::Slider) {
                                const float old = element->value;
                                updateSlider(*canvas, *element, mouseX, targetWidth, targetHeight);
                                if (emitEvents && std::abs(old - element->value) > 0.0001f) {
                                    emit(*element,
                                         element->changeEvent,
                                         true,
                                         false,
                                         element->value);
                                }
                            }
                            if (emitEvents) {
                                const bool hasValue = element->type == GameplayUIType::Checkbox ||
                                                      element->type == GameplayUIType::Slider;
                                emit(*element,
                                     element->clickEvent,
                                     hasValue,
                                     element->checked,
                                     element->value);
                            }
                        }
                    }
                }
                pressed_ = {};
            }
            if (!mouseDown && !mousePressed && pressed_.valid()) {
                pressed_ = {};
            }
        } else {
            // Paused gameplay, lost focus and editor previews remain inert. Clear
            // hover so re-enabling input can emit a fresh enter event.
            if (emitEvents && hovered_.valid() && world.alive(hovered_.canvas)) {
                if (const auto* canvas = world.tryGet<GameplayUI>(hovered_.canvas)) {
                    if (const auto* element = find(canvas, hovered_.element)) {
                        emit(*element, element->leaveEvent);
                    }
                }
            }
            hovered_ = {};
            pressed_ = {};
        }
    }

    // Draws all active canvases and routes pointer interaction.
    void draw(World& world,
              ImDrawList* drawList,
              float targetWidth,
              float targetHeight,
              float mouseX = -1,
              float mouseY = -1,
              bool inputEnabled = false,
              bool mouseDown = false,
              bool mousePressed = false,
              bool mouseReleased = false,
              bool emitEvents = false) {
        if (!drawList || targetWidth <= 0 || targetHeight <= 0) {
            return;
        }
        processInput(world,
                     targetWidth,
                     targetHeight,
                     mouseX,
                     mouseY,
                     inputEnabled,
                     mouseDown,
                     mousePressed,
                     mouseReleased,
                     emitEvents);
        const auto docs = canvases(world);
        drawList->PushTexture(ImGui::GetIO().Fonts->TexRef);
        for (const auto& doc : docs) {
            const float scaleX = targetWidth / std::max(1, doc.canvas->width);
            const float scaleY = targetHeight / std::max(1, doc.canvas->height);
            for (const auto& element : doc.canvas->elements) {
                if (!element.visible) {
                    continue;
                }
                const auto bounds = rect(*doc.canvas, element, targetWidth, targetHeight);
                const bool isHovered = inputEnabled && hovered_ == GameplayUIElementRef{doc.entity,
                                                                                          element.id};
                drawElement(*drawList, element, bounds, scaleX, scaleY, isHovered);
            }
        }
        drawList->PopTexture();
    }

    static void drawElement(ImDrawList& drawList,
                            const GameplayUIElement& element,
                            const GameplayUIRect& bounds,
                            float scaleX,
                            float scaleY,
                            bool hovered = false,
                            bool selected = false) {
        if (bounds.width <= 0 || bounds.height <= 0) {
            return;
        }
        const float fontScale = std::sqrt(std::max(.0001f, scaleX * scaleY));
        const float fontSize = std::clamp(element.fontSize * fontScale, 8.f, 128.f);
        float colorMultiplier = element.enabled ? 1.f : .55f;
        if (hovered && element.enabled) {
            colorMultiplier = 1.16f;
        }
        const ImVec2 min(bounds.x, bounds.y), max(bounds.x + bounds.width, bounds.y + bounds.height);
        const float rounding = std::clamp(bounds.height * .14f, 0.f, 12.f * fontScale);
        const auto fill = color(element.color, colorMultiplier);
        if (element.type == GameplayUIType::Panel) {
            drawList.AddRectFilled(min, max, fill, rounding);
            drawList.AddRect(min, max, IM_COL32(255, 255, 255, 55), rounding);
        } else if (element.type == GameplayUIType::Button) {
            drawList.AddRectFilled(min, max, fill, rounding);
            drawList.AddRect(min, max, IM_COL32(255, 255, 255, 100), rounding);
        } else if (element.type == GameplayUIType::Text) {
            // Text is intentionally transparent; its color and font size remain
            // independently editable in the Designer.
        } else if (element.type == GameplayUIType::Checkbox) {
            drawList.AddRectFilled(min, max, fill, rounding);
            const float box = std::clamp(bounds.height * .52f, 12.f * fontScale, 32.f * fontScale);
            const ImVec2 boxMin(bounds.x + 8.f * scaleX,
                                bounds.y + (bounds.height - box) * .5f);
            const ImVec2 boxMax(boxMin.x + box, boxMin.y + box);
            drawList.AddRectFilled(boxMin, boxMax, IM_COL32(16, 21, 30, 210), 3.f * fontScale);
            drawList.AddRect(boxMin, boxMax, IM_COL32(255, 255, 255, 190), 3.f * fontScale);
            if (element.checked) {
                drawList.AddLine(ImVec2(boxMin.x + box * .2f, boxMin.y + box * .52f),
                                 ImVec2(boxMin.x + box * .43f, boxMin.y + box * .76f),
                                 IM_COL32(255, 255, 255, 255),
                                 std::max(1.5f, 2.f * fontScale));
                drawList.AddLine(ImVec2(boxMin.x + box * .43f, boxMin.y + box * .76f),
                                 ImVec2(boxMin.x + box * .82f, boxMin.y + box * .22f),
                                 IM_COL32(255, 255, 255, 255),
                                 std::max(1.5f, 2.f * fontScale));
            }
        } else if (element.type == GameplayUIType::Slider) {
            drawList.AddRectFilled(min, max, fill, rounding);
            const float left = bounds.x + std::min(12.f * scaleX, bounds.width * .12f);
            const float right = bounds.x + bounds.width - std::min(12.f * scaleX, bounds.width * .12f);
            const float trackY = bounds.y + bounds.height * .72f;
            const float t = element.maximum > element.minimum
                                ? std::clamp((element.value - element.minimum) /
                                                 (element.maximum - element.minimum),
                                             0.f,
                                             1.f)
                                : 0.f;
            drawList.AddLine(ImVec2(left, trackY), ImVec2(right, trackY),
                             IM_COL32(16, 21, 30, 220), std::max(3.f, 5.f * fontScale));
            drawList.AddLine(ImVec2(left, trackY), ImVec2(left + (right - left) * t, trackY),
                             IM_COL32(115, 205, 255, 255), std::max(3.f, 5.f * fontScale));
            drawList.AddCircleFilled(ImVec2(left + (right - left) * t, trackY),
                                     std::max(5.f, 7.f * fontScale), IM_COL32(255, 255, 255, 255));
        }

        const char* text = element.text.c_str();
        if (*text) {
            const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize,
                                                                    4096.f,
                                                                    bounds.width,
                                                                    text,
                                                                    nullptr);
            ImVec2 textPos(bounds.x + 10.f * scaleX,
                           bounds.y + (bounds.height - textSize.y) * .5f);
            if (element.type == GameplayUIType::Checkbox) {
                const float box = std::clamp(bounds.height * .52f, 12.f * fontScale, 32.f * fontScale);
                textPos.x = bounds.x + box + 18.f * scaleX;
            } else if (element.type == GameplayUIType::Slider) {
                textPos.y = bounds.y + 4.f * scaleY;
                char value[48];
                std::snprintf(value, sizeof(value), "%.2f", double(element.value));
                const ImVec2 valueSize = ImGui::GetFont()->CalcTextSizeA(
                    fontSize * .75f, 4096.f, bounds.width, value, nullptr);
                drawList.AddText(ImGui::GetFont(),
                                 fontSize * .75f,
                                 ImVec2(bounds.x + bounds.width - valueSize.x - 8.f * scaleX,
                                        bounds.y + 4.f * scaleY),
                                 color(element.textColor, element.enabled ? 1.f : .65f),
                                 value);
            }
            drawList.PushClipRect(min, max, true);
            const float wrapWidth =
                std::max(1.f, bounds.x + bounds.width - textPos.x - 8.f * scaleX);
            drawList.AddText(ImGui::GetFont(),
                             fontSize,
                             textPos,
                             color(element.textColor, element.enabled ? 1.f : .65f),
                             text,
                             nullptr,
                             wrapWidth);
            drawList.PopClipRect();
        }
        if (selected) {
            drawList.AddRect(ImVec2(min.x - 2, min.y - 2),
                             ImVec2(max.x + 2, max.y + 2),
                             IM_COL32(90, 210, 255, 255),
                             2.f,
                             0,
                             2.f);
        }
    }
};

// Draw screen-space gameplay UI over an already-rendered OpenGL framebuffer.
// Call after ImGui::Render() in the editor, while its OpenGL backend/context is
// current. The player instead draws into its normal ImGui frame.
inline void renderGameplayUIOverlay(World& world,
                                   GameplayUIRuntime& runtime,
                                   int width,
                                   int height,
                                   float mouseX = -1,
                                   float mouseY = -1,
                                   bool inputEnabled = false,
                                   bool mouseDown = false,
                                   bool mousePressed = false,
                                   bool mouseReleased = false,
                                   bool emitEvents = false) {
    if (width <= 0 || height <= 0 || !ImGui::GetCurrentContext()) {
        return;
    }
    bool found = false;
    world.each<GameplayUI>([&](Entity, GameplayUI&) { found = true; });
    if (!found) {
        runtime.reset();
        return;
    }
    ImDrawList overlay(ImGui::GetDrawListSharedData());
    overlay._ResetForNewFrame();
    overlay.PushClipRect(ImVec2(0, 0), ImVec2(float(width), float(height)), true);
    runtime.draw(world,
                 &overlay,
                 float(width),
                 float(height),
                 mouseX,
                 mouseY,
                 inputEnabled,
                 mouseDown,
                 mousePressed,
                 mouseReleased,
                 emitEvents);
    overlay.PopClipRect();
    ImDrawData data;
    data.Valid = true;
    data.DisplayPos = ImVec2(0, 0);
    data.DisplaySize = ImVec2(float(width), float(height));
    data.FramebufferScale = ImVec2(1, 1);
    if (const auto* frame = ImGui::GetDrawData()) {
        data.Textures = frame->Textures;
    }
    data.AddDrawList(&overlay);
    ImGui_ImplOpenGL3_RenderDrawData(&data);
}
