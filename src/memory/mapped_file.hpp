#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
namespace LowMemory {
// Immutable regular-file mapping. Views borrow until close; caller must prevent
// concurrent writers/truncation. Resident pages are OS-accounted, not heap bytes.
class MappedFile {
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
#ifdef _WIN32
    void* file_ = nullptr;
    void* mapping_ = nullptr;
#else
    int file_ = -1;
#endif
  public:
    MappedFile() = default;
    ~MappedFile();
    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;
    bool open(const std::filesystem::path&, std::size_t maxBytes = SIZE_MAX) noexcept;
    void close() noexcept;
    std::size_t size() const noexcept {
        return size_;
    }
    const std::uint8_t* data() const noexcept {
        return data_;
    }
};
} // namespace LowMemory
