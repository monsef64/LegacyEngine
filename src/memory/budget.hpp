#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

namespace LowMemory {
enum class Tag : std::uint8_t {
    Core,
    Level,
    Frame,
    Entities,
    Particles,
    Meshes,
    Textures,
    Materials,
    Shaders,
    Scripts,
    Physics,
    Staging,
    Documents,
    Count
};
constexpr std::size_t tagCount = static_cast<std::size_t>(Tag::Count);
struct Usage {
    std::size_t current = 0, peak = 0, limit = 0;
    std::uint32_t blocks = 0;
};
// Thread-safe fixed-size accounting (allocations may originate in load workers).
// Logger is configured at startup only. Counts only adopters;
// logical resource bytes and reserved arenas must not count the same bytes twice.
// Tracker must outlive every allocator/cache using it.
class Budget {
    mutable std::mutex mutex_;
    bool fitsUnlocked(Tag, std::size_t) const noexcept;
    std::array<Usage, tagCount> rows_{};
    std::array<std::size_t, tagCount> pressure_{};
    std::size_t current_ = 0, peak_ = 0, totalLimit_ = 0;

  public:
    using Logger = void (*)(const char*, Tag, std::size_t) noexcept;
    Logger logger = nullptr; // borrowed, nonallocating callback; no reentry
    Budget();
    ~Budget();
    Budget(const Budget&) = delete;
    Budget& operator=(const Budget&) = delete;
    bool acquire(Tag tag, std::size_t bytes) noexcept;
    void release(Tag tag, std::size_t bytes) noexcept;
    bool fits(Tag tag, std::size_t bytes) const noexcept;
    using PressureRequests = std::array<std::size_t, tagCount>;
    PressureRequests takePressureRequests() noexcept;
    void requestPressure(Tag tag, std::size_t bytes) noexcept;
    Usage usage(Tag tag) const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto i = static_cast<std::size_t>(tag);
        if (i >= tagCount) {
            return {};
        }
        auto result = rows_[i];
        if (tag == Tag::Meshes) {
            result.limit = SIZE_MAX; // accounting-only domain
        }
        return result;
    }
    std::size_t current() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return current_;
    }
    std::size_t peak() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return peak_;
    }
    std::size_t limit() const noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return totalLimit_;
    }
    // Startup only. Strict key=MiB configuration, atomic update on success.
    bool configure(const std::filesystem::path&, std::string& error);
    bool clean() const noexcept {
        return current() == 0;
    }
    static const char* name(Tag) noexcept;
};
Budget& coreBudget(); // process lifetime; no eager memory reservation
// Long-lived backing allocations only, not a replacement for global new.
void* allocate(Budget&, Tag, std::size_t bytes, std::size_t alignment) noexcept;
void deallocate(Budget&, Tag, void*, std::size_t bytes, std::size_t alignment) noexcept;
} // namespace LowMemory
