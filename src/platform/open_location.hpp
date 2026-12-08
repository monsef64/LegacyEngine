#pragma once
#include "platform/desktop_open.hpp"

// No shell interpolation. Windows/macOS reveal files; Linux opens their parent.
inline void openLocation(const std::filesystem::path& path) {
    const auto absolute = std::filesystem::absolute(path);
    if (!std::filesystem::exists(absolute)) {
        throw std::runtime_error("Location no longer exists");
    }
    const bool directory = std::filesystem::is_directory(absolute);
#ifdef _WIN32
    const auto native = absolute.string();
    const char* folderArgs[]{"explorer.exe", native.c_str(), nullptr};
    const char* fileArgs[]{"explorer.exe", "/select,", native.c_str(), nullptr};
    if (launchDesktopCommand(directory ? folderArgs : fileArgs)) {
        return;
    }
#elif defined(__APPLE__)
    const auto native = absolute.string();
    const char* folderArgs[]{"open", native.c_str(), nullptr};
    const char* fileArgs[]{"open", "-R", native.c_str(), nullptr};
    if (launchDesktopCommand(directory ? folderArgs : fileArgs)) {
        return;
    }
#else
    const auto folder = (directory ? absolute : absolute.parent_path()).string();
    const char* xdg[]{"xdg-open", folder.c_str(), nullptr};
    if (launchDesktopCommand(xdg)) {
        return;
    }
    const char* gio[]{"gio", "open", folder.c_str(), nullptr};
    if (launchDesktopCommand(gio)) {
        return;
    }
#endif
    openDesktopURL(desktopFileURL(directory ? absolute : absolute.parent_path()));
}
