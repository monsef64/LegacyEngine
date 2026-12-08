#pragma once
#include "effects/wind_state.hpp"
#include <SDL3/SDL.h>
#include <glad/gl.h>
namespace Winds {
inline void upload(GLuint program, const Wind& wind) {
    const auto d = direction(wind);
    glUniform3f(glGetUniformLocation(program, "uWindDirection"), d.x, d.y, d.z);
    glUniform4f(glGetUniformLocation(program, "uWindDynamics"),
                wind.enabled ? wind.strength : 0,
                wind.speed,
                wind.frequency,
                wind.turbulence);
    glUniform2f(
        glGetUniformLocation(program, "uWindResponse"), wind.grassStrength, wind.treeStrength);
    glUniform1f(glGetUniformLocation(program, "uWindTime"), float(double(SDL_GetTicksNS()) * 1e-9));
}
} // namespace Winds
