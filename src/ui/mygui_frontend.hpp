#pragma once

#include <SDL3/SDL.h>

class Renderer;

// Run the optional MyGUI v3.5.5 editor frontend against the production renderer.
// The SDL window and renderer are owned by engineMain and remain alive on return.
bool runMyGuiFrontend(SDL_Window* window, Renderer& renderer, bool smokeTest);
