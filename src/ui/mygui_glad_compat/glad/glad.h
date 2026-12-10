#pragma once

// MyGUI 3.5.5's OpenGL3 platform includes glad 1 on Windows. The engine uses
// glad 2; keep the upstream include name while sharing the engine's loaded GL API.
#include <glad/gl.h>
