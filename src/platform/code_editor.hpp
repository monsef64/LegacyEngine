#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <stdexcept>
#include <string>

// Explicit executable + argument array. Never pass a project filename to a shell.
inline void launchCodeEditor(int editor, const std::filesystem::path& file) {
    std::string command = editor == 1 ? "code" : "zed";
#ifdef _WIN32
    if (editor == 1) {
        // The PATH shim is usually code.cmd; launch Code.exe directly instead.
        for (const char* variable : {"LOCALAPPDATA", "ProgramFiles", "ProgramFiles(x86)"}) {
            const char* base = SDL_getenv(variable);
            if (!base) {
                continue;
            }
            auto path = std::filesystem::path(base);
            if (std::string(variable) == "LOCALAPPDATA") {
                path /= "Programs";
            }
            path /= "Microsoft VS Code/Code.exe";
            if (std::filesystem::is_regular_file(path)) {
                command = path.string();
                break;
            }
        }
    }
#endif
    const auto path = std::filesystem::absolute(file).string();
    const char* args[]{command.c_str(), path.c_str(), nullptr};
    auto properties = SDL_CreateProperties();
    if (!properties) {
        throw std::runtime_error(SDL_GetError());
    }
    const bool configured =
        SDL_SetPointerProperty(properties,
                               SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                               const_cast<void*>(static_cast<const void*>(args))) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    auto* process = configured ? SDL_CreateProcessWithProperties(properties) : nullptr;
    SDL_DestroyProperties(properties);
    if (!process) {
        throw std::runtime_error(
            std::string("Cannot launch code editor; install Code/Zed and its CLI on PATH: ") +
            SDL_GetError());
    }
    SDL_DestroyProcess(process);
}
