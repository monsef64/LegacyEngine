#pragma once

#include "core/components.hpp"
#include "ui/gameplay_ui.hpp"
#include <SDL3/SDL.h>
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
    bool inputEnabled = false; // Pointer events are inside the Game view.
    bool keyboardEnabled = false; // The Game view owns keyboard focus.
    bool emitEvents = false; // False for the editor's non-gameplay preview.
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

};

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
