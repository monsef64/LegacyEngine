#pragma once
#include <SDL3/SDL.h>

// Current-context checks shared by renderer and GPU-backed asset previews.
namespace GraphicsContext {
inline bool current() {
    return SDL_GL_GetCurrentContext() != nullptr;
}
} // namespace GraphicsContext
