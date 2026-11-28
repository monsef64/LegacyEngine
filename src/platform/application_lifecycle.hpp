#pragma once

// Native window-close requests complete immediately; no script pre-quit hooks.
namespace ApplicationLifecycle {
inline bool quitRequested = false;
inline void requestQuit() {
    quitRequested = true;
}
inline bool quitReady() {
    return quitRequested;
}
inline void cancelQuit() {
    quitRequested = false;
}
} // namespace ApplicationLifecycle
