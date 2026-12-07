#pragma once
#include "assets/assets.hpp"
#include <SDL3/SDL.h>
#include <memory>

// Runs in AssetBrowser's import worker. The editor never loads decoder staging data
// for a single-file source import. Use an argument vector, not a shell command.
inline std::string importModelProcess(const AssetManager& assets,
                                      const std::filesystem::path& source,
                                      const std::string& folder) {
    const char* base = SDL_GetBasePath();
    if (!base) {
        throw std::runtime_error("Cannot locate model converter executable");
    }
#ifdef _WIN32
    const auto executable = (std::filesystem::path(base) / "LegacyEngine.exe").string();
#else
    const auto executable = (std::filesystem::path(base) / "LegacyEngine").string();
#endif
    const auto stem = source.stem().string();
    auto relative = (std::filesystem::path(folder) / (stem + ".lemesh")).generic_string();
    for (unsigned suffix = 2; std::filesystem::exists(assets.resolve(relative)); ++suffix) {
        relative =
            (std::filesystem::path(folder) / (stem + " (" + std::to_string(suffix) + ").lemesh"))
                .generic_string();
    }
    const auto input = std::filesystem::absolute(source).string();
    const auto output = assets.resolve(relative).string();
    const char* args[]{
        executable.c_str(), "--convert-model", input.c_str(), output.c_str(), nullptr};
    const auto properties = SDL_CreateProperties();
    if (!properties) {
        throw std::runtime_error(SDL_GetError());
    }
    const bool configured =
        SDL_SetPointerProperty(properties,
                               SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                               const_cast<void*>(static_cast<const void*>(args))) &&
        SDL_SetNumberProperty(
            properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL) &&
        SDL_SetNumberProperty(
            properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    auto* raw = configured ? SDL_CreateProcessWithProperties(properties) : nullptr;
    SDL_DestroyProperties(properties);
    if (!raw) {
        throw std::runtime_error(std::string("Cannot start model converter: ") + SDL_GetError());
    }
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> process(raw, SDL_DestroyProcess);
    int exitCode = -1;
    if (!SDL_WaitProcess(process.get(), true, &exitCode)) {
        throw std::runtime_error(std::string("Cannot wait for model converter: ") + SDL_GetError());
    }
    if (exitCode != 0) {
        throw std::runtime_error(
            "Model converter failed (exit " + std::to_string(exitCode) +
            "). The source was not changed. Check converter stderr for details.");
    }
    if (!std::filesystem::is_regular_file(output)) {
        throw std::runtime_error("Model converter produced no asset");
    }
    return relative;
}
