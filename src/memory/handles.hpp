#pragma once
#include <cstdint>
namespace LowMemory {
// 16-bit index + 16-bit generation. Generation zero is invalid. A slot is
// permanently retired before generation wraps, so stale handles never revive.
struct Handle {
    std::uint32_t value = 0;
    explicit operator bool() const noexcept {
        return value != 0;
    }
    std::uint16_t index() const noexcept {
        return std::uint16_t(value);
    }
    std::uint16_t generation() const noexcept {
        return std::uint16_t(value >> 16);
    }
    static Handle make(std::uint16_t i, std::uint16_t g) noexcept {
        return {std::uint32_t(g) << 16 | i};
    }
};
constexpr std::uint32_t nameId(const char* name) noexcept {
    std::uint32_t h = 2166136261u;
    while (*name) {
        h ^= static_cast<unsigned char>(*name++);
        h *= 16777619u;
    }
    return h;
}
#ifndef NDEBUG
// Optional bounded collision/name table. Never populated in release builds.
struct DebugNames {
    struct Entry {
        std::uint32_t id = 0;
        char text[92]{};
        bool used = false;
    };
    Entry entries[256]{};
    bool add(const char*) noexcept;
    const char* find(std::uint32_t) const noexcept;
};
#endif
} // namespace LowMemory
