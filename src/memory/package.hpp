#pragma once
#include "memory/mapped_file.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
namespace LowMemory {
// Owns read-only OS mapping and OS file handles; views die on close/destruction.
// Open/close only during explicit load/unload, never per frame. Mapped resident
// pages are OS-accounted, not charged as committed bytes to Budget.
class Package {
    MappedFile mapping_;
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;

  public:
    Package() = default;
    ~Package();
    Package(const Package&) = delete;
    Package& operator=(const Package&) = delete;
    bool open(const std::filesystem::path&) noexcept;
    void close() noexcept;
    std::size_t size() const noexcept {
        return size_;
    }
    // LMPK v1 little endian: 16-byte header (magic,version,count,reserved),
    // followed by count 32-byte descriptors: id:u32,codec:u32,offset:u64,
    // stored:u64,decoded:u64. codec 0=raw, 1=raw LZ4 block (not LZ4 frame).
    struct Chunk {
        const std::uint8_t* data = nullptr;
        std::size_t stored = 0, decoded = 0;
        std::uint32_t codec = 0;
    };
    bool chunk(std::uint32_t id, Chunk&) const noexcept;
    // Destination belongs to caller (normally scratch arena). No allocations.
    static bool decode(const Chunk&, void* destination, std::size_t capacity) noexcept;
};
} // namespace LowMemory
