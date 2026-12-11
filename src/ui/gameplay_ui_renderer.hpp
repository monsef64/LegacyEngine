#pragma once

#include "core/components.hpp"
#include "ui/gameplay_ui.hpp"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

class AssetManager;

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

// Coordinates in the SDL window are mapped into a possibly inset Game view and
// then into the UI canvas' reference units. width/height are target framebuffer
// pixels; layoutWidth/layoutHeight are the authoring/pointer coordinate space.
struct GameplayUIInputTarget {
    SDL_Window* window = nullptr;
    int width = 1, height = 1;
    float layoutWidth = 1, layoutHeight = 1;
    float viewX = 0, viewY = 0, viewWidth = 1, viewHeight = 1;
    bool inputEnabled = false;
    bool emitEvents = false;
};

class GameplayUIRuntime {
    struct Impl;
    std::unique_ptr<Impl> impl_;
    GameplayUIElementRef hovered_, pressed_;

  public:
    GameplayUIRuntime();
    ~GameplayUIRuntime();
    GameplayUIRuntime(const GameplayUIRuntime&) = delete;
    GameplayUIRuntime& operator=(const GameplayUIRuntime&) = delete;
    GameplayUIRuntime(GameplayUIRuntime&&) noexcept;
    GameplayUIRuntime& operator=(GameplayUIRuntime&&) noexcept;

    void reset();
    // True when an enabled input-blocking element or active press owns the
    // pointer. Coordinates and target sizes use layoutWidth/layoutHeight units.
    bool capturesPointer(World& world,
                         float x,
                         float y,
                         float layoutWidth,
                         float layoutHeight,
                         bool inputEnabled) const;

    // Renderer-independent interaction path retained for CPU validation and
    // editor tooling. Runtime applications route SDL events through RmlUi.
    void processInput(World& world,
                      float targetWidth,
                      float targetHeight,
                      float mouseX = -1,
                      float mouseY = -1,
                      bool inputEnabled = false,
                      bool mouseDown = false,
                      bool mousePressed = false,
                      bool mouseReleased = false,
                      bool emitEvents = false);
    void updateHover(World& world,
                     float x,
                     float y,
                     float layoutWidth,
                     float layoutHeight,
                     bool inputEnabled,
                     bool emitEvents);

    // Translate relevant SDL3 input through RmlUi's SDL platform backend.
    // Returns true if the event should be withheld from gameplay input.
    bool processEvent(World& world,
                      const AssetManager& assets,
                      SDL_Event& event,
                      const GameplayUIInputTarget& target);

    // Render to the framebuffer currently bound by the caller. RmlUi's GL3
    // backend composites into this framebuffer rather than framebuffer zero.
    void render(World& world,
                const AssetManager& assets,
                int width,
                int height,
                float layoutWidth,
                float layoutHeight,
                float mouseX,
                float mouseY,
                bool inputEnabled,
                bool emitEvents);

    static GameplayUIRect rect(const GameplayUI& canvas,
                               const GameplayUIElement& element,
                               float targetWidth,
                               float targetHeight,
                               float originX = 0,
                               float originY = 0,
                               float scaleXOverride = -1,
                               float scaleYOverride = -1);
    static bool interactive(const GameplayUIElement& element);

    // Dear ImGui is still used for native editor tools. This method draws the
    // Designer's 2D preview; the actual game UI is authored/rendered by RmlUi.
    static void drawElement(ImDrawList& drawList,
                            const GameplayUIElement& element,
                            const GameplayUIRect& bounds,
                            float scaleX,
                            float scaleY,
                            bool hovered = false,
                            bool selected = false);

  private:
    static ImU32 color(const GameplayUIColor& source, float multiplier = 1.f) {
        return ImGui::ColorConvertFloat4ToU32(
            ImVec4(std::clamp(source.r * multiplier, 0.f, 1.f),
                   std::clamp(source.g * multiplier, 0.f, 1.f),
                   std::clamp(source.b * multiplier, 0.f, 1.f),
                   std::clamp(source.a * multiplier, 0.f, 1.f)));
    }
};

inline void GameplayUIRuntime::drawElement(ImDrawList& drawList,
                                           const GameplayUIElement& element,
                                           const GameplayUIRect& bounds,
                                           float scaleX,
                                           float scaleY,
                                           bool hovered,
                                           bool selected) {
    if (bounds.width <= 0 || bounds.height <= 0 || !ImGui::GetCurrentContext()) {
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
        const float wrapWidth = std::max(1.f, bounds.x + bounds.width - textPos.x - 8.f * scaleX);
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

inline void renderGameplayUIOverlay(World& world,
                                    GameplayUIRuntime& runtime,
                                    const AssetManager& assets,
                                    int width,
                                    int height,
                                    float layoutWidth,
                                    float layoutHeight,
                                    float mouseX = -1,
                                    float mouseY = -1,
                                    bool inputEnabled = false,
                                    bool emitEvents = false) {
    if (width <= 0 || height <= 0 || layoutWidth <= 0 || layoutHeight <= 0) {
        return;
    }
    runtime.render(world,
                   assets,
                   width,
                   height,
                   layoutWidth,
                   layoutHeight,
                   mouseX,
                   mouseY,
                   inputEnabled,
                   emitEvents);
}
