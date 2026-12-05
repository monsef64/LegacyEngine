#include "memory/package.hpp"
#include <cstring>
#include <limits>
namespace LowMemory {
namespace {
std::uint32_t u32(const std::uint8_t* p) noexcept {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 |
           std::uint32_t(p[3]) << 24;
}
std::uint64_t u64(const std::uint8_t* p) noexcept {
    return u32(p) | std::uint64_t(u32(p + 4)) << 32;
}
} // namespace
Package::~Package() = default;
void Package::close() noexcept {
    data_ = nullptr;
    size_ = 0;
    mapping_.close();
}
bool Package::open(const std::filesystem::path& path) noexcept {
    close();
    if (!mapping_.open(path)) {
        return false;
    }
    data_ = mapping_.data();
    size_ = mapping_.size();
    if (!data_ || size_ < 16 || std::memcmp(data_, "LMPK", 4) || u32(data_ + 4) != 1 ||
        u32(data_ + 12) != 0 || u32(data_ + 8) > (size_ - 16) / 32) {
        close();
        return false;
    }
    // Reject malformed descriptors at open, not after a GPU load begins.
    for (std::uint32_t i = 0; i < u32(data_ + 8); ++i) {
        auto* d = data_ + 16 + std::size_t(i) * 32;
        auto offset = u64(d + 8), stored = u64(d + 16), decoded = u64(d + 24);
        if (u32(d + 4) > 1 || offset < 16 + std::uint64_t(u32(data_ + 8)) * 32 || offset > size_ ||
            stored > size_ - offset || decoded > SIZE_MAX || !decoded ||
            (!u32(d + 4) && stored != decoded)) {
            close();
            return false;
        }
    }
    return true;
}
bool Package::chunk(std::uint32_t id, Chunk& out) const noexcept {
    out = {};
    if (!data_) {
        return false;
    }
    for (std::uint32_t i = 0; i < u32(data_ + 8); ++i) {
        auto* d = data_ + 16 + std::size_t(i) * 32;
        if (u32(d) == id) {
            out = {data_ + std::size_t(u64(d + 8)),
                   std::size_t(u64(d + 16)),
                   std::size_t(u64(d + 24)),
                   u32(d + 4)};
            return true;
        }
    }
    return false;
}
bool Package::decode(const Chunk& c, void* dest, std::size_t capacity) noexcept {
    if (!dest || !c.data || !c.decoded || c.decoded > capacity) {
        return false;
    }
    auto* out = static_cast<std::uint8_t*>(dest);
    if (c.codec == 0) {
        if (c.stored != c.decoded) {
            return false;
        }
        std::memcpy(out, c.data, c.decoded);
        return true;
    }
    if (c.codec != 1) {
        return false;
    }
    std::size_t in = 0, written = 0;
    auto length = [&](std::size_t& n) noexcept {
        if (n != 15) {
            return true;
        }
        std::uint8_t b;
        do {
            if (in >= c.stored) {
                return false;
            }
            b = c.data[in++];
            if (n > SIZE_MAX - b) {
                return false;
            }
            n += b;
        } while (b == 255);
        return true;
    };
    while (in < c.stored) {
        auto token = c.data[in++];
        std::size_t literal = token >> 4;
        if (!length(literal) || literal > c.stored - in || literal > c.decoded - written) {
            return false;
        }
        std::memcpy(out + written, c.data + in, literal);
        in += literal;
        written += literal;
        if (in == c.stored) {
            return written == c.decoded;
        }
        if (c.stored - in < 2) {
            return false;
        }
        std::size_t offset = c.data[in] | std::size_t(c.data[in + 1]) << 8;
        in += 2;
        if (!offset || offset > written) {
            return false;
        }
        std::size_t match = token & 15;
        if (!length(match) || match > SIZE_MAX - 4) {
            return false;
        }
        match += 4;
        if (match > c.decoded - written) {
            return false;
        }
        for (std::size_t i = 0; i < match; ++i) {
            out[written] = out[written - offset];
            ++written;
        }
    }
    return false;
}
} // namespace LowMemory
