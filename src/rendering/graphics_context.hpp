#pragma once
#include <SDL3/SDL.h>

// Host adapter for current-context checks. SDL remains the default for the
// shipping editor/player. A Qt host supplies its own checker before rendering.
// Set once on the render thread; callbacks must not throw.
namespace GraphicsContext {
using CurrentCheck = bool (*)();
inline thread_local CurrentCheck hostCurrent = nullptr;
inline bool current() {
    return hostCurrent ? hostCurrent() : SDL_GL_GetCurrentContext() != nullptr;
}
} // namespace GraphicsContext
