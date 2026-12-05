#include "memory/mapped_file.hpp"
#include <cstring>
#include <limits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace LowMemory {
MappedFile::~MappedFile() {
    close();
}
void MappedFile::close() noexcept {
#ifdef _WIN32
    if (data_) {
        UnmapViewOfFile(data_);
    }
    if (mapping_) {
        CloseHandle(mapping_);
    }
    if (file_) {
        CloseHandle(file_);
    }
    mapping_ = nullptr;
    file_ = nullptr;
#else
    if (data_) {
        munmap(const_cast<std::uint8_t*>(data_), size_);
    }
    if (file_ >= 0) {
        ::close(file_);
    }
    file_ = -1;
#endif
    data_ = nullptr;
    size_ = 0;
}
bool MappedFile::open(const std::filesystem::path& path, std::size_t maxBytes) noexcept {
    close();
#ifdef _WIN32
    auto f = CreateFileW(path.c_str(),
                         GENERIC_READ,
                         FILE_SHARE_READ,
                         nullptr,
                         OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
                         nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    file_ = f;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(f, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
        close();
        return false;
    }
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(f, &length) || length.QuadPart <= 0 ||
        std::uint64_t(length.QuadPart) > maxBytes) {
        close();
        return false;
    }
    size_ = std::size_t(length.QuadPart);
    mapping_ = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!mapping_) {
        close();
        return false;
    }
    data_ = static_cast<const std::uint8_t*>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0));
#else
    file_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (file_ < 0) {
        return false;
    }
    struct stat info{};
    if (fstat(file_, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        std::uint64_t(info.st_size) > maxBytes) {
        close();
        return false;
    }
    size_ = std::size_t(info.st_size);
    auto* p = mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, file_, 0);
    if (p != MAP_FAILED) {
        data_ = static_cast<const std::uint8_t*>(p);
    }
#endif
    if (!data_) {
        close();
        return false;
    }
    return true;
}
} // namespace LowMemory
