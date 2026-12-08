#pragma once
#include <SDL3/SDL.h>
#include <filesystem>
#include <stdexcept>
#include <string>

inline bool launchDesktopCommand(const char* const* args) {
    const auto properties = SDL_CreateProperties();
    if (!properties) {
        return false;
    }
    const bool configured =
        SDL_SetPointerProperty(properties,
                               SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                               const_cast<void*>(static_cast<const void*>(args))) &&
        SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
    auto* process = configured ? SDL_CreateProcessWithProperties(properties) : nullptr;
    SDL_DestroyProperties(properties);
    if (!process) {
        return false;
    }
    SDL_DestroyProcess(process);
    return true;
}
inline void openDesktopURL(const std::string& url) {
#ifdef __linux__
    // SDL's URL launcher is not available in every Linux backend/package.
    const char* xdg[]{"xdg-open", url.c_str(), nullptr};
    if (launchDesktopCommand(xdg)) {
        return;
    }
    const char* gio[]{"gio", "open", url.c_str(), nullptr};
    if (launchDesktopCommand(gio)) {
        return;
    }
#endif
    if (!SDL_OpenURL(url.c_str())) {
        throw std::runtime_error(std::string("Cannot open link: ") + SDL_GetError());
    }
}
inline std::string desktopFileURL(const std::filesystem::path& path) {
    const auto raw = std::filesystem::absolute(path).generic_u8string();
    std::string encoded;
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '/' || c == ':' || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded += char(c);
        } else {
            encoded += '%';
            encoded += hex[c >> 4];
            encoded += hex[c & 15];
        }
    }
    if (encoded.rfind("//", 0) == 0) {
        return "file:" + encoded;
    }
    return (encoded.front() == '/' ? "file://" : "file:///") + encoded;
}
