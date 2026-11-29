#pragma once
#include "input/input.hpp"
#include "scripting/gameplay_services.hpp"

// Host-only SDL adapter. The VM/compiler do not link SDL or cache input pointers.
inline void configureScriptInput(ScriptServices& services) {
    services.inputButton = [](int device, int index, const std::string& name, int phase) {
        auto* input = InputState::current;
        if (!input || !input->enabled || phase < 0 || phase > 2 || name.size() > 128) {
            return false;
        }
        if (index < 0) {
            if (device == 0) {
                index = SDL_GetScancodeFromName(name.c_str());
            } else if (device == 1) {
                index = !SDL_strcasecmp(name.c_str(), "left")     ? 1
                        : !SDL_strcasecmp(name.c_str(), "middle") ? 2
                        : !SDL_strcasecmp(name.c_str(), "right")  ? 3
                        : !SDL_strcasecmp(name.c_str(), "x1")     ? 4
                        : !SDL_strcasecmp(name.c_str(), "x2")     ? 5
                                                                  : 0;
            } else {
                index = !SDL_strcasecmp(name.c_str(), "south")  ? SDL_GAMEPAD_BUTTON_SOUTH
                        : !SDL_strcasecmp(name.c_str(), "east") ? SDL_GAMEPAD_BUTTON_EAST
                        : !SDL_strcasecmp(name.c_str(), "west") ? SDL_GAMEPAD_BUTTON_WEST
                        : !SDL_strcasecmp(name.c_str(), "north")
                            ? SDL_GAMEPAD_BUTTON_NORTH
                            : SDL_GetGamepadButtonFromString(name.c_str());
            }
        }
        if (device == 0 && index > 0 && index < SDL_SCANCODE_COUNT) {
            return phase == 0   ? input->pressed[index]
                   : phase == 1 ? input->keys[index]
                                : input->released[index];
        }
        if (device == 1 && index > 0 && index < 9 && input->mouseEnabled) {
            return phase == 0   ? input->mousePressed[index]
                   : phase == 1 ? input->mouse[index]
                                : input->mouseReleased[index];
        }
        if (device == 2 && index >= 0 && index < SDL_GAMEPAD_BUTTON_COUNT) {
            return phase == 0   ? input->padPressed[index]
                   : phase == 1 ? input->pad[index]
                                : input->padReleased[index];
        }
        return false;
    };
    services.inputVector = [](int kind) {
        auto* input = InputState::current;
        if (!input || !input->enabled) {
            return Vec3{};
        }
        if (kind >= 3) {
            int axis = kind == 4 ? 2 : 0;
            return Vec3{input->axes[axis], input->axes[axis + 1], 0};
        }
        if (!input->mouseEnabled) {
            return Vec3{};
        }
        return kind == 0   ? Vec3{input->x, input->y, 0}
               : kind == 1 ? Vec3{input->dx, input->dy, 0}
                           : Vec3{input->wheelX, input->wheelY, 0};
    };
    services.inputPadAxis = [](int axis, const std::string& name) {
        auto* input = InputState::current;
        if (!input || !input->enabled || name.size() > 128) {
            return 0.f;
        }
        if (axis < 0) {
            axis = SDL_GetGamepadAxisFromString(name.c_str());
        }
        return axis >= 0 && axis < SDL_GAMEPAD_AXIS_COUNT ? input->axes[axis] : 0.f;
    };
    services.inputCursor = [](int op) {
        auto* input = InputState::current;
        if (!input || !input->window) {
            return false;
        }
        if (op == 2) {
            return !input->mouseLocked && !input->sceneLocked && SDL_CursorVisible();
        }
        if (op == 3) {
            return input->mouseLocked;
        }
        // Never let an inactive script hide the editor cursor. Showing is safe.
        if (op == 0 && !input->enabled) {
            return false;
        }
        return input->showCursor(op == 1);
    };
}
