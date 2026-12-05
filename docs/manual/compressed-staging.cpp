// Manual real zlib/Zstandard/CBOR staging exercise; no automated target.
#include "memory/staging_reservation.hpp"
#include "project/json_io.hpp"
#include <cassert>
#include <iostream>
#include <sstream>
#include <zlib.h>
template <class Allocator>
static std::string envelope(std::size_t count,
                            const std::vector<unsigned char, Allocator>& packed) {
    std::string result;
    for (unsigned i = 0; i < 8; ++i) {
        result.push_back(char((std::uint64_t(count) >> (8 * i)) & 255));
    }
    result.append(reinterpret_cast<const char*>(packed.data()), packed.size());
    return result;
}
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto blocks = budget.usage(LowMemory::Tag::Staging).blocks;
    Json original{{"format", "manual"}, {"values", {1, 2, 3}}, {"text", std::string(4096, 'x')}};
    const auto plain = Json::to_cbor(original);
    uLongf size = compressBound(plain.size());
    DocumentBytes zlib(size);
    assert(compress2(zlib.data(), &size, plain.data(), plain.size(), 6) == Z_OK);
    zlib.resize(size);
    const auto zstd = compressAssetZstd(plain.data(), plain.size());
    const auto baseline = budget.current();
    for (bool modern : {false, true}) {
        const auto& packed = modern ? zstd : zlib;
        const auto encoded = envelope(plain.size(), packed);
        {
            std::istringstream stream(encoded);
            assert(readCompressedMesh(stream, 1024 * 1024, modern) == original);
        }
        assert(budget.current() == baseline);
        {
            LowMemory::StagingReservation busy;
            busy.reserve(budget.usage(LowMemory::Tag::Staging).limit);
            std::istringstream stream(encoded);
            bool deferred = false;
            try {
                readCompressedMesh(stream, 1024 * 1024, modern);
            } catch (const ResourceBudget::Deferred&) {
                deferred = true;
            }
            assert(deferred);
        }
        assert(budget.current() == baseline);
        {
            // Permit the two byte vectors but deny native codec workspace.
            LowMemory::StagingReservation busy;
            busy.reserve(budget.usage(LowMemory::Tag::Staging).limit - plain.size() -
                         packed.size());
            const auto held = budget.current();
            std::istringstream stream(encoded);
            bool rejected = false;
            try {
                readCompressedMesh(stream, 1024 * 1024, modern);
            } catch (const std::bad_alloc&) {
                rejected = true;
            }
            assert(rejected && budget.current() == held);
        }
        assert(budget.current() == baseline);
        {
            std::istringstream stream(
                envelope(budget.usage(LowMemory::Tag::Staging).limit, packed));
            bool oversized = false;
            try {
                readCompressedMesh(stream, 128 * 1024 * 1024, modern);
            } catch (const std::length_error&) {
                oversized = true;
            }
            assert(oversized);
        }
        {
            auto corrupt = encoded;
            corrupt[8] = char(0xff);
            std::istringstream stream(corrupt);
            bool rejected = false;
            try {
                readCompressedMesh(stream, 1024 * 1024, modern);
            } catch (const std::exception&) {
                rejected = true;
            }
            assert(rejected && budget.current() == baseline);
        }
        {
            std::istringstream stream(envelope(1, std::vector<unsigned char>(1025, 0)));
            bool rejected = false;
            try {
                readCompressedMesh(stream, 1024, modern);
            } catch (const std::runtime_error&) {
                rejected = true;
            }
            assert(rejected && budget.current() == baseline);
        }
    }
    assert(budget.usage(LowMemory::Tag::Staging).blocks == blocks);
    std::cout
        << "COMPRESSED_STAGING_OK real zlib/Zstandard CBOR compatibility; shared pressure; combined-size rejection; bounded encoded input; corrupt cleanup; clean tracking\n";
}
