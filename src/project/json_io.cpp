#include "project/json_io.hpp"
#include "memory/staging_allocator.hpp"
#include <cmath>
#include <simdjson.h>
namespace {
Json convert(simdjson::dom::element element, int depth) {
    if (depth > 64) {
        throw std::runtime_error("JSON nesting exceeds limit");
    }
    using simdjson::dom::element_type;
    switch (element.type()) {
    case element_type::ARRAY: {
        Json result = Json::array();
        for (auto value : element.get_array()) {
            result.push_back(convert(value, depth + 1));
        }
        return result;
    }
    case element_type::OBJECT: {
        Json result = Json::object();
        for (auto field : element.get_object()) {
            result[std::string(field.key)] = convert(field.value, depth + 1);
        }
        return result;
    }
    case element_type::INT64:
        return std::int64_t(element.get_int64());
    case element_type::UINT64:
        return std::uint64_t(element.get_uint64());
    case element_type::DOUBLE:
        return double(element.get_double());
    case element_type::STRING:
        return std::string(std::string_view(element.get_string()));
    case element_type::BOOL:
        return bool(element.get_bool());
    case element_type::NULL_VALUE:
        return nullptr;
    }
    throw std::runtime_error("Unsupported JSON element");
}
} // namespace
static Json parseJsonView(std::string_view text, std::size_t limit, std::size_t inputHeld) {
    if (text.size() > limit) {
        throw std::runtime_error("JSON exceeds configured size limit");
    }
    try {
        // Do not pin the largest imported document's padded input/tape in every
        // worker thread for its lifetime. The returned DOM owns its values.
        // The pinned simdjson DOM implementation has no allocator callbacks.
        // Reserve a conservative envelope before its first allocation: tape
        // <= 8*(capacity+66), strings <= 5*capacity/3+128,
        // indexes <= 4*(capacity+73), padded input <= capacity+64.
        // 16*capacity+64KiB also bounds depth stacks/implementation overhead
        // for our explicit depth 66. Re-audit on a simdjson upgrade.
        const auto capacity = std::max<std::size_t>(text.size(), 64);
        if (capacity > (SIZE_MAX - 64 * 1024) / 16) {
            throw std::length_error("JSON parser workspace size overflow");
        }
        LowMemory::StagingReservation workspace;
        workspace.reserve(capacity * 16 + 64 * 1024, inputHeld);
        simdjson::dom::parser parser(capacity);
        const auto allocation = parser.allocate(capacity, 66);
        if (allocation == simdjson::MEMALLOC) {
            throw std::bad_alloc();
        }
        if (allocation) {
            throw simdjson::simdjson_error(allocation);
        }
        auto document = parser.parse(text.data(), text.size());
        return convert(document.value(), 0);
    } catch (const simdjson::simdjson_error& e) {
        throw std::runtime_error(std::string("Invalid JSON: ") + e.what());
    }
}

Json parseJson(const std::string& text, std::size_t limit) {
    return parseJsonView(text, limit, 0);
}
Json readJsonText(std::istream& stream, std::size_t limit) {
    const auto start = stream.tellg();
    if (start == std::istream::pos_type(-1)) {
        throw std::runtime_error("JSON requires seekable input");
    }
    stream.seekg(0, std::ios::end);
    const auto end = stream.tellg();
    if (end == std::istream::pos_type(-1) || end < start || std::uint64_t(end - start) > limit ||
        std::uint64_t(end - start) > std::uint64_t(std::numeric_limits<std::streamsize>::max())) {
        throw std::length_error("JSON input exceeds size limit");
    }
    stream.seekg(start);
    if (!stream) {
        throw std::runtime_error("Cannot seek JSON input");
    }
    const auto size = std::size_t(end - start);
    const auto capacity = std::max<std::size_t>(size, 64);
    if (capacity > (SIZE_MAX - 64 * 1024) / 16) {
        throw std::length_error("JSON parser workspace size overflow");
    }
    const auto workspace = capacity * 16 + 64 * 1024;
    auto& budget = LowMemory::coreBudget();
    const auto ceiling = std::min(budget.usage(LowMemory::Tag::Staging).limit, budget.limit());
    if (workspace > ceiling || size > ceiling - workspace) {
        throw std::length_error("JSON input/parser working set exceeds staging limit");
    }
    std::vector<char, LowMemory::StagingAllocator<char>> text(size);
    if (size) {
        stream.read(text.data(), std::streamsize(size));
    }
    if (!stream || stream.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("JSON changed/truncated while reading");
    }
    return parseJsonView(std::string_view(size ? text.data() : "", size), limit, size);
}

// Mesh envelope: magic, little-endian CBOR byte count, then a compressed stream (v1 zlib, v2
// Zstandard). Limits are applied before allocation and checked again after inflation.
#include <zlib.h>
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>
namespace {
void* codecAllocate(void*, std::size_t bytes) {
    return LowMemory::ownedAllocate(LowMemory::Tag::Staging, bytes, alignof(std::max_align_t));
}
void codecFree(void*, void* pointer) {
    LowMemory::ownedFree(pointer);
}
voidpf zlibAllocate(voidpf context, uInt count, uInt bytes) {
    if (bytes && count > SIZE_MAX / bytes) {
        return nullptr;
    }
    return codecAllocate(context, std::size_t(count) * bytes);
}
const ZSTD_customMem assetCodecMemory{codecAllocate, codecFree, nullptr};
struct InflateState {
    z_stream stream{};
    InflateState() {
        stream.zalloc = zlibAllocate;
        stream.zfree = codecFree;
        if (inflateInit(&stream) != Z_OK) {
            throw std::bad_alloc();
        }
    }
    ~InflateState() {
        inflateEnd(&stream);
    }
};
} // namespace

DocumentBytes compressAssetZstd(const void* data, std::size_t size) {
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context(
        ZSTD_createCCtx_advanced(assetCodecMemory), ZSTD_freeCCtx);
    if (!context) {
        throw std::runtime_error("Cannot allocate Zstandard compression context");
    }
    auto parameter = [&](ZSTD_cParameter key, int value) {
        if (ZSTD_isError(ZSTD_CCtx_setParameter(context.get(), key, value))) {
            throw std::runtime_error("Cannot configure Zstandard compression");
        }
    };
    parameter(ZSTD_c_compressionLevel, 22);
    // Maximum effort without the hundreds of MiB required by unrestricted
    // ultra-level tables. This is a disk-size policy, not runtime memory compression.
    parameter(ZSTD_c_windowLog, 23);
    parameter(ZSTD_c_chainLog, 20);
    parameter(ZSTD_c_hashLog, 20);
    parameter(ZSTD_c_nbWorkers, 0);
    parameter(ZSTD_c_checksumFlag, 1);
    DocumentBytes packed(ZSTD_compressBound(size));
    const auto count = ZSTD_compress2(context.get(), packed.data(), packed.size(), data, size);
    if (ZSTD_isError(count)) {
        throw std::runtime_error("Zstandard asset compression failed");
    }
    packed.resize(count);
    return packed;
}
void writeAssetDocument(std::ostream& out, const Json& document) {
    DocumentBytes plain;
    Json::to_cbor(document, plain);
    if (plain.empty() || plain.size() > 256 * 1024 * 1024) {
        throw std::runtime_error("Expanded asset exceeds 256 MiB limit");
    }
    const auto packed = compressAssetZstd(plain.data(), plain.size());
    out.write("LEMZ0002", 8); // Existing CBOR/Zstd envelope; old readers already support it.
    for (unsigned i = 0; i < 8; ++i) {
        out.put(char((std::uint64_t(plain.size()) >> (8 * i)) & 255));
    }
    out.write(reinterpret_cast<const char*>(packed.data()), std::streamsize(packed.size()));
}
Json readCompressedMesh(std::istream& stream, std::size_t limit, bool zstandard) {
    unsigned char size[8]{};
    stream.read(reinterpret_cast<char*>(size), 8);
    if (!stream) {
        throw std::runtime_error("Truncated compressed mesh header");
    }
    std::uint64_t count = 0;
    for (int i = 0; i < 8; ++i) {
        count |= std::uint64_t(size[i]) << (8 * i);
    }
    if (!count || count > limit) {
        throw std::runtime_error("Expanded mesh exceeds size limit");
    }
    // Built-in compressed asset inputs are seekable files/string streams. Measure
    // before allocation; iterator construction could consume unbounded input.
    const auto start = stream.tellg();
    if (start == std::istream::pos_type(-1)) {
        throw std::runtime_error("Compressed asset requires seekable input");
    }
    stream.seekg(0, std::ios::end);
    const auto end = stream.tellg();
    if (end == std::istream::pos_type(-1) || end < start || std::uint64_t(end - start) > limit ||
        end == start) {
        throw std::runtime_error("Invalid compressed mesh size");
    }
    stream.seekg(start);
    if (!stream) {
        throw std::runtime_error("Cannot seek compressed asset");
    }
    const auto stored = std::size_t(end - start);
    const auto stagingLimit = std::min(LowMemory::coreBudget().usage(LowMemory::Tag::Staging).limit,
                                       LowMemory::coreBudget().limit());
    if (count > stagingLimit || stored > stagingLimit - std::size_t(count)) {
        throw std::length_error("Compressed asset input/output exceeds staging limit");
    }
    using Bytes = std::vector<unsigned char, LowMemory::StagingAllocator<unsigned char>>;
    Bytes packed(stored);
    stream.read(reinterpret_cast<char*>(packed.data()), std::streamsize(stored));
    if (!stream || stream.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("Compressed asset changed/truncated while reading");
    }
    Bytes plain(std::size_t(count), 0);
    if (zstandard) {
        std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context(
            ZSTD_createDCtx_advanced(assetCodecMemory), ZSTD_freeDCtx);
        if (!context) {
            throw std::bad_alloc();
        }
        const auto length = ZSTD_decompressDCtx(
            context.get(), plain.data(), plain.size(), packed.data(), packed.size());
        if (ZSTD_isError(length) || length != count) {
            throw std::runtime_error("Corrupt Zstandard mesh");
        }
        return Json::from_cbor(plain, true, true);
    }
    if (packed.size() > std::numeric_limits<uInt>::max() ||
        plain.size() > std::numeric_limits<uInt>::max()) {
        throw std::length_error("zlib asset exceeds stream limits");
    }
    InflateState decoder;
    decoder.stream.next_in = packed.data();
    decoder.stream.avail_in = uInt(packed.size());
    decoder.stream.next_out = plain.data();
    decoder.stream.avail_out = uInt(plain.size());
    const auto result = inflate(&decoder.stream, Z_FINISH);
    if (result == Z_MEM_ERROR) {
        throw std::bad_alloc();
    }
    if (result != Z_STREAM_END || decoder.stream.total_out != count) {
        throw std::runtime_error("Corrupt compressed mesh");
    }
    return Json::from_cbor(plain, true, true);
}
// One retained container across all workers, rather than one large DOM per
// embedded member or per thread. Callers keep immutable snapshots while in use.
#include <atomic>
#include <mutex>
namespace {
std::atomic<std::uint64_t> containerGeneration{0};
std::mutex containerCacheMutex;
std::shared_ptr<const Json> retainedContainer;
} // namespace
void releaseModelContainerCache() {
    std::lock_guard<std::mutex> lock(containerCacheMutex);
    retainedContainer.reset();
}
void invalidateModelContainer() {
    ++containerGeneration;
    releaseModelContainerCache();
}
std::shared_ptr<const Json> readModelContainer(const std::filesystem::path& path,
                                               const std::string& reference) {
    auto& mutex = containerCacheMutex;
    static std::filesystem::path key;
    static std::string referenceKey;
    static bool cachedSettingsExist = false;
    static std::filesystem::file_time_type modified;
    static std::uintmax_t bytes = 0;
    static std::uint64_t generation = 0;
    auto& cached = retainedContainer;
    struct DependencyStamp {
        std::filesystem::path path;
        std::filesystem::file_time_type stamp;
        std::uintmax_t size;
    };
    static std::vector<DependencyStamp> dependencies;
    const auto file = std::filesystem::absolute(path).lexically_normal();
    const auto stamp = std::filesystem::last_write_time(file);
    const auto size = std::filesystem::file_size(file);
    const auto version = containerGeneration.load();
    const auto settingsFile = std::filesystem::path(file.string() + ".import.json");
    const bool settingsExist =
        sourceModelAsset(file.generic_string()) && std::filesystem::is_regular_file(settingsFile);
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (cached && key == file && referenceKey == reference && modified == stamp &&
            bytes == size && generation == version && cachedSettingsExist == settingsExist) {
            bool unchanged = true;
            for (const auto& dependency : dependencies) {
                std::error_code ec;
                const auto changed = std::filesystem::last_write_time(dependency.path, ec);
                if (ec || changed != dependency.stamp ||
                    std::filesystem::file_size(dependency.path, ec) != dependency.size || ec) {
                    unchanged = false;
                    break;
                }
            }
            if (unchanged) {
                return cached;
            }
        }
        // The optional previous snapshot is not needed to build its replacement.
        // Readers retain shared ownership, but an idle cached DOM must not
        // double document-budget pressure while importing another model.
        cached.reset();
    }
    std::vector<DependencyStamp> sourceDependencies;
    if (sourceModelAsset(file.generic_string())) {
        for (const auto& dependency : modelSourceDependencies(file)) {
            sourceDependencies.push_back({dependency,
                                          std::filesystem::last_write_time(dependency),
                                          std::filesystem::file_size(dependency)});
        }
    }
    Json decoded = sourceModelAsset(file.generic_string()) ? decodeSourceModel(file)
                                                           : readJsonFile(file, 256 * 1024 * 1024);
    if (settingsExist) {
        const auto settings = readJsonFile(settingsFile, 4096);
        if (settings.value("format", "") != "LegacyModelImport" ||
            settings.value("version", 0) != 1) {
            throw std::runtime_error("Invalid source model import settings");
        }
        const auto scale = settings.at("importScale").get<float>();
        if (!std::isfinite(scale) || scale < .000001f || scale > 1000000.f) {
            throw std::runtime_error("Import scale must be between 0.000001 and 1000000");
        }
        decoded["importScale"] = scale;
    }
    if (sourceModelAsset(file.generic_string()) && !reference.empty()) {
        const auto old = file.filename().generic_string();
        auto remap = [&](auto&& self, Json& value) -> void {
            if (value.is_string()) {
                auto text = value.get<std::string>();
                if (text == old || text.compare(0, old.size() + 1, old + "#") == 0) {
                    value = reference + text.substr(old.size());
                }
            } else if (value.is_object() || value.is_array()) {
                for (auto& child : value) {
                    self(self, child);
                }
            }
        };
        remap(remap, decoded);
        if (decoded.contains("subAssetNames")) {
            Json labels = Json::object();
            for (auto it = decoded["subAssetNames"].begin(); it != decoded["subAssetNames"].end();
                 ++it) {
                auto name = it.key();
                if (name.compare(0, old.size() + 1, old + "#") == 0) {
                    name = reference + name.substr(old.size());
                }
                labels[name] = it.value();
            }
            decoded["subAssetNames"] = std::move(labels);
        }
    }
    auto document = std::make_shared<const Json>(std::move(decoded));
    // Large containers are still readable, but don't retain an unbounded DOM.
    // The import format's decoded byte limit remains enforced by readJsonFile.
    std::uint64_t decodedBytes = size;
    {
        std::ifstream input(file, std::ios::binary);
        unsigned char header[16]{};
        input.read(reinterpret_cast<char*>(header), sizeof(header));
        if (input.gcount() == 16 &&
            (std::string(reinterpret_cast<char*>(header), 8) == "LEMZ0001" ||
             std::string(reinterpret_cast<char*>(header), 8) == "LEMZ0002")) {
            decodedBytes = 0;
            for (int i = 0; i < 8; ++i) {
                decodedBytes |= std::uint64_t(header[8 + i]) << (8 * i);
            }
        }
    }
    const bool retain = decodedBytes <= 32 * 1024 * 1024;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (retain && version == containerGeneration.load() &&
            std::filesystem::last_write_time(file) == stamp &&
            std::filesystem::file_size(file) == size) {
            cached = document;
            dependencies = std::move(sourceDependencies);
            key = file;
            referenceKey = reference;
            cachedSettingsExist = settingsExist;
            modified = stamp;
            bytes = size;
            generation = version;
        }
    }
    return document;
}
