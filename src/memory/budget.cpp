#include "memory/budget.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <new>
#include <sstream>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace LowMemory {
namespace {
constexpr std::size_t MiB = 1024 * 1024;
constexpr const char* names[]{"core",
                              "level",
                              "frame",
                              "entities",
                              "particles",
                              "meshes",
                              "textures",
                              "materials",
                              "shaders",
                              "scripts",
                              "physics",
                              "staging",
                              "documents"};
void logEvent(const char* event, Tag tag, std::size_t bytes) noexcept {
    char buffer[192];
    const int n = std::snprintf(
        buffer, sizeof(buffer), "[low-memory] %s %s %zu bytes\n", event, Budget::name(tag), bytes);
    if (n <= 0) {
        return;
    }
    const auto len = static_cast<unsigned>(n) < sizeof(buffer)
                         ? static_cast<unsigned>(n)
                         : static_cast<unsigned>(sizeof(buffer) - 1);
#ifdef _WIN32
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), buffer, len, &written, nullptr);
#else
    const auto ignored = ::write(STDERR_FILENO, buffer, len);
    (void)ignored;
#endif
}
} // namespace
Budget::Budget() : totalLimit_(96 * MiB) {
    constexpr std::size_t limits[]{4, 20, 2, 24, 8, 16, 32, 2, 2, 32, 32, 64, 32};
    for (std::size_t i = 0; i < tagCount; ++i) {
        rows_[i].limit = limits[i] * MiB;
    }
    logger = logEvent;
}
Budget::~Budget() {
#ifdef LEGACY_MEMORY_DEBUG
    for (std::size_t i = 0; i < tagCount; ++i) {
        if (rows_[i].current && logger) {
            logger("shutdown.leak", static_cast<Tag>(i), rows_[i].current);
        }
    }
#endif
}
const char* Budget::name(Tag tag) noexcept {
    auto i = static_cast<std::size_t>(tag);
    return i < tagCount ? names[i] : "invalid";
}
bool Budget::fits(Tag tag, std::size_t n) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return fitsUnlocked(tag, n);
}
bool Budget::fitsUnlocked(Tag tag, std::size_t n) const noexcept {
    auto i = static_cast<std::size_t>(tag);
    if (i >= tagCount) {
        return false;
    }
    // Mesh/model RAM is measured but no longer admitted against configured
    // mesh or total RAM ceilings. Keep representability/accounting safeguards.
    if (n > std::numeric_limits<std::size_t>::max() - rows_[i].current ||
        n > std::numeric_limits<std::size_t>::max() - current_) {
        return false;
    }
    if (tag == Tag::Meshes) {
        return true;
    }
    const auto limitedCurrent = current_ - rows_[static_cast<std::size_t>(Tag::Meshes)].current;
    return n <= rows_[i].limit && rows_[i].current <= rows_[i].limit - n && n <= totalLimit_ &&
           limitedCurrent <= totalLimit_ - n;
}
bool Budget::acquire(Tag tag, std::size_t n) noexcept {
    if (!n) {
        return true;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!fitsUnlocked(tag, n)) {
        const auto index = static_cast<std::size_t>(tag);
        if (index < tagCount && n <= rows_[index].limit && n <= totalLimit_) {
            pressure_[index] = std::max(pressure_[index], n);
        }
        if (logger) {
            logger("budget.reject", tag, n);
        }
        return false;
    }
    auto& r = rows_[static_cast<std::size_t>(tag)];
    if (r.blocks == UINT32_MAX) {
        return false;
    }
    r.current += n;
    if (r.current > r.peak) {
        r.peak = r.current;
    }
    ++r.blocks;
    current_ += n;
    if (current_ > peak_) {
        peak_ = current_;
    }
    return true;
}
Budget::PressureRequests Budget::takePressureRequests() noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    auto result = pressure_;
    pressure_.fill(0);
    return result;
}
void Budget::requestPressure(Tag tag, std::size_t bytes) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto i = static_cast<std::size_t>(tag);
    if (i < tagCount && bytes <= rows_[i].limit && bytes <= totalLimit_) {
        pressure_[i] = std::max(pressure_[i], bytes);
    }
}
void Budget::release(Tag tag, std::size_t n) noexcept {
    if (!n) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto i = static_cast<std::size_t>(tag);
    assert(i < tagCount && rows_[i].current >= n && rows_[i].blocks);
    if (i >= tagCount || rows_[i].current < n || !rows_[i].blocks) {
        return;
    }
    rows_[i].current -= n;
    --rows_[i].blocks;
    current_ -= n;
}
bool Budget::configure(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path);
    if (!in) {
        error = "Cannot open memory budget config";
        return false;
    }
    auto limits = rows_;
    auto total = totalLimit_;
    std::array<bool, tagCount + 1> seen{};
    std::string line;
    unsigned number = 0;
    auto fail = [&] {
        error = "Invalid memory budget at line " + std::to_string(number);
        return false;
    };
    while (std::getline(in, line)) {
        ++number;
        line = line.substr(0, line.find('#'));
        if (line.find_first_not_of(" \t\r") == std::string::npos) {
            continue;
        }
        auto eq = line.find('=');
        if (eq == std::string::npos) {
            return fail();
        }
        std::string key = line.substr(0, eq);
        auto a = key.find_first_not_of(" \t"), b = key.find_last_not_of(" \t");
        if (a == std::string::npos) {
            return fail();
        }
        key = key.substr(a, b - a + 1);
        std::size_t index = tagCount;
        if (key != "total") {
            for (index = 0; index < tagCount && key != names[index]; ++index) {
            }
            if (index == tagCount) {
                return fail();
            }
        }
        std::istringstream value(line.substr(eq + 1));
        std::uint64_t mib = 0;
        std::string extra;
        if (!(value >> mib) || (value >> extra) || mib == 0 ||
            mib > std::numeric_limits<std::size_t>::max() / MiB || seen[index]) {
            return fail();
        }
        seen[index] = true;
        auto bytes = std::size_t(mib) * MiB;
        if (index == tagCount) {
            total = bytes;
        } else {
            limits[index].limit = bytes;
        }
    }
    if (in.bad()) {
        return fail();
    }
    if (total < current_) {
        return fail();
    }
    for (std::size_t i = 0; i < tagCount; ++i) {
        if (limits[i].limit < rows_[i].current) {
            return fail();
        }
    }
    rows_ = limits;
    totalLimit_ = total;
    error.clear();
    return true;
}
Budget& coreBudget() {
    static Budget budget;
    return budget;
}
void* allocate(Budget& b, Tag tag, std::size_t n, std::size_t align) noexcept {
    if (!n || !align || (align & (align - 1)) || !b.acquire(tag, n)) {
        return nullptr;
    }
    auto* p = ::operator new(n, std::align_val_t(align), std::nothrow);
    if (!p) {
        b.release(tag, n);
        return nullptr;
    }
#ifdef LEGACY_MEMORY_DEBUG
    std::memset(p, 0xcd, n);
#endif
    return p;
}
void deallocate(Budget& b, Tag tag, void* p, std::size_t n, std::size_t align) noexcept {
    if (!p) {
        return;
    }
#ifdef LEGACY_MEMORY_DEBUG
    std::memset(p, 0xdd, n);
#endif
    ::operator delete(p, std::align_val_t(align));
    b.release(tag, n);
}
} // namespace LowMemory
