#pragma once

#include "core/components.hpp"
#include <SDL3/SDL.h>
#include <memory>

class AssetManager;

// SDL coordinates are mapped into the Game view before they are forwarded to
// RmlUi. The view may be an inset ImGui image or a separate gameplay window.
struct CanvasInputTarget {
    SDL_Window* window = nullptr;
    int width = 1, height = 1;
    float layoutWidth = 1, layoutHeight = 1;
    float viewX = 0, viewY = 0, viewWidth = 1, viewHeight = 1;
    bool inputEnabled = false;
    bool keyboardEnabled = false;
};

class CanvasRuntime {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    CanvasRuntime();
    ~CanvasRuntime();
    CanvasRuntime(const CanvasRuntime&) = delete;
    CanvasRuntime& operator=(const CanvasRuntime&) = delete;
    CanvasRuntime(CanvasRuntime&&) noexcept;
    CanvasRuntime& operator=(CanvasRuntime&&) noexcept;

    void reset();
    bool capturesPointer(const World& world, bool inputEnabled) const;

    // Returns true when the event is consumed by an assigned RML document.
    bool processEvent(World& world,
                      const AssetManager& assets,
                      SDL_Event& event,
                      const CanvasInputTarget& target);

    // Render into the framebuffer currently bound by the caller.
    void render(World& world,
                const AssetManager& assets,
                int width,
                int height,
                float layoutWidth,
                float layoutHeight,
                bool inputEnabled);
};

inline void renderCanvasOverlay(World& world,
                                CanvasRuntime& runtime,
                                const AssetManager& assets,
                                int width,
                                int height,
                                float layoutWidth,
                                float layoutHeight,
                                bool inputEnabled = false) {
    if (width <= 0 || height <= 0 || layoutWidth <= 0 || layoutHeight <= 0) {
        return;
    }
    runtime.render(world, assets, width, height, layoutWidth, layoutHeight, inputEnabled);
}
