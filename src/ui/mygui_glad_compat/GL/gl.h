#pragma once

// MyGUI 3.5.5's OpenGL3 platform includes the system GL header on Linux.
// Forward it to the engine's loaded glad 2 API so both renderers share dispatch.
#include <glad/gl.h>
