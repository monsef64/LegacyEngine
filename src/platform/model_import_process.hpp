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
            properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL) &&
        SDL_SetNumberProperty(
            properties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_APP);
    auto* raw = configured ? SDL_CreateProcessWithProperties(properties) : nullptr;
    SDL_DestroyProperties(properties);
    if (!raw) {
        throw std::runtime_error(std::string("Cannot start model converter: ") + SDL_GetError());
    }
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> process(raw, SDL_DestroyProcess);
    auto* errors = static_cast<SDL_IOStream*>(SDL_GetPointerProperty(
        SDL_GetProcessProperties(process.get()), SDL_PROP_PROCESS_STDERR_POINTER, nullptr));
    if (!errors) {
        SDL_KillProcess(process.get(), true);
        SDL_WaitProcess(process.get(), true, nullptr);
        throw std::runtime_error("Cannot capture model converter stderr");
    }
    // Drain while the child runs: waiting first can deadlock on a full stderr
    // pipe. Keep only a bounded tail, but drain every byte even after the cap.
    constexpr std::size_t maxDiagnostic = 16 * 1024;
    std::string diagnostic;
    bool truncated = false;
    int exitCode = -1;
    bool exited = false;
    std::string readError;
    for (;;) {
        char bytes[4096];
        const auto size = SDL_ReadIO(errors, bytes, sizeof(bytes));
        if (size) {
            if (diagnostic.size() + size > maxDiagnostic) {
                diagnostic.erase(0, diagnostic.size() + size - maxDiagnostic);
                truncated = true;
            }
            diagnostic.append(bytes, size);
            continue;
        }
        const auto status = SDL_GetIOStatus(errors);
        if (status == SDL_IO_STATUS_ERROR) {
            readError = SDL_GetError();
            SDL_KillProcess(process.get(), true);
            SDL_WaitProcess(process.get(), true, &exitCode);
            exited = true;
            break;
        }
        if (!exited) {
            exited = SDL_WaitProcess(process.get(), false, &exitCode);
        }
        if (exited) {
            // Re-read after observing exit so its final pipe write is included.
            const auto finalSize = SDL_ReadIO(errors, bytes, sizeof(bytes));
            if (finalSize) {
                if (diagnostic.size() + finalSize > maxDiagnostic) {
                    diagnostic.erase(0, diagnostic.size() + finalSize - maxDiagnostic);
                    truncated = true;
                }
                diagnostic.append(bytes, finalSize);
                continue;
            }
            break;
        }
        SDL_Delay(2);
    }
    // Subprocess data is untrusted text: strip terminal control bytes, keeping
    // tabs/newlines, before including it in editor or terminal diagnostics.
    for (auto& c : diagnostic) {
        if ((static_cast<unsigned char>(c) < 32 && c != '\n' && c != '\t') || c == 127) {
            c = ' ';
        }
    }
    while (!diagnostic.empty() && (diagnostic.back() == '\n' || diagnostic.back() == ' ')) {
        diagnostic.pop_back();
    }
    if (truncated) {
        diagnostic = "[earlier converter output truncated]\n" + diagnostic;
    }
    if (exitCode != 0 || !readError.empty()) {
        auto message = "Cannot import '" + source.filename().string() + "' (converter exit " +
                       std::to_string(exitCode) + "). The source was not changed.";
        if (!diagnostic.empty()) {
            message += "\n" + diagnostic;
        } else {
            message += " No stderr details were produced.";
        }
        if (!readError.empty()) {
            message += "\nCannot read converter stderr: " + readError;
        }
        throw std::runtime_error(message);
    }
    if (!diagnostic.empty()) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Model converter '%s': %s",
                    source.filename().string().c_str(),
                    diagnostic.c_str());
    }
    if (!std::filesystem::is_regular_file(output)) {
        throw std::runtime_error("Model converter produced no asset");
    }
    return relative;
}
