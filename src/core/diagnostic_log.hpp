#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

// Bounded persistent diagnostics, no per-frame queue and no in-memory log history.
// No SDL dependency: usable from cache code and workers without callback recursion.
namespace Diagnostics {
inline std::atomic<bool> detailed{true};
inline std::mutex mutex;
inline std::filesystem::path folder;
inline std::string lastError;
inline std::size_t written = 0;
inline constexpr std::size_t maxBytes = 8 * 1024 * 1024;
inline void configure(const std::filesystem::path& directory) {
    std::lock_guard<std::mutex> lock(mutex);
    folder = directory;
    written = 0;
}
inline std::filesystem::path directory() {
    std::lock_guard<std::mutex> lock(mutex);
    if (folder.empty()) {
        folder = std::filesystem::temp_directory_path() / "LegacyEngine" / "Logs";
    }
    return folder;
}
inline void event(const char* category, const std::string& message, bool always = false) noexcept {
    if (!always && !detailed.load(std::memory_order_relaxed)) {
        return;
    }
    try {
        std::lock_guard<std::mutex> lock(mutex);
        if (folder.empty()) {
            folder = std::filesystem::temp_directory_path() / "LegacyEngine" / "Logs";
        }
        std::filesystem::create_directories(folder);
        const auto file = folder / "engine.log";
        std::error_code ec;
        if (!written && std::filesystem::exists(file, ec)) {
            written = std::size_t(std::filesystem::file_size(file, ec));
        }
        if (written + std::min<std::size_t>(message.size(), 65536) + 128 > maxBytes) {
            std::filesystem::remove(folder / "engine.log.3", ec);
            for (int i = 2; i >= 0; --i) {
                const auto from = i ? folder / ("engine.log." + std::to_string(i)) : file;
                const auto to = folder / ("engine.log." + std::to_string(i + 1));
                if (std::filesystem::exists(from, ec)) {
                    std::filesystem::rename(from, to, ec);
                    if (ec) {
                        lastError = ec.message();
                        return;
                    }
                }
            }
            written = 0;
        }
#ifdef _WIN32
        auto* output = _wfopen(file.c_str(), L"ab");
#else
        auto* output = std::fopen(file.c_str(), "ab");
#endif
        if (!output) {
            lastError = "Cannot open diagnostic log";
            return;
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
        const int n = std::fprintf(output,
                                   "[%lld epoch-ms] [thread:%zu] [%s] %.*s\n",
                                   static_cast<long long>(ms),
                                   thread,
                                   category,
                                   int(std::min<std::size_t>(message.size(), 65536)),
                                   message.c_str());
        const auto closed = std::fclose(output);
        if (n < 0 || closed != 0) {
            lastError = "Diagnostic log write failed";
        } else {
            written += std::size_t(n);
            lastError.clear();
        }
    } catch (...) { /* Diagnostics must never abort resource cleanup or rendering. */
    }
}
// Build messages inside the exception boundary too, especially while the
// resource coordinator is under memory pressure or inside an SDL C callback.
template <class Fn>
inline void record(const char* category, Fn&& makeMessage, bool always = false) noexcept {
    if (!always && !detailed.load(std::memory_order_relaxed)) {
        return;
    }
    try {
        event(category, makeMessage(), always);
    } catch (...) {
    }
}
inline std::string error() {
    std::lock_guard<std::mutex> lock(mutex);
    return lastError;
}
} // namespace Diagnostics
