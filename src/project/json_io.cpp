#include "project/json_io.hpp"
#include "memory/staging_allocator.hpp"
#include <cmath>
#include <simdjson.h>
#include <streambuf>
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
namespace {
using CodecBytes = std::vector<char, LowMemory::StagingAllocator<char>>;
class CountBuffer final : public std::streambuf {
    std::size_t limit_, count_ = 0;
    std::streamsize xsputn(const char*, std::streamsize n) override {
        if (n < 0 || std::size_t(n) > limit_ - count_) {
            throw std::length_error("Expanded asset exceeds size limit");
        }
        count_ += std::size_t(n);
        return n;
    }
    int_type overflow(int_type c) override {
        if (traits_type::eq_int_type(c, traits_type::eof())) {
            return traits_type::not_eof(c);
        }
        xsputn(nullptr, 1);
        return c;
    }

  public:
    explicit CountBuffer(std::size_t limit) : limit_(limit) {}
    std::size_t count() const {
        return count_;
    }
};
class ZstdWriteBuffer final : public std::streambuf {
    std::ostream& target_;
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context_;
    CodecBytes input_{CodecBytes(64 * 1024)}, output_{CodecBytes(64 * 1024)};
    void drain(ZSTD_EndDirective mode) {
        ZSTD_inBuffer in{pbase(), std::size_t(pptr() - pbase()), 0};
        std::size_t remaining;
        do {
            ZSTD_outBuffer out{output_.data(), output_.size(), 0};
            remaining = ZSTD_compressStream2(context_.get(), &out, &in, mode);
            if (ZSTD_isError(remaining)) {
                throw std::runtime_error("Asset compression failed");
            }
            target_.write(output_.data(), std::streamsize(out.pos));
            if (!target_) {
                throw std::runtime_error("Cannot write compressed asset");
            }
        } while (in.pos < in.size || (mode == ZSTD_e_end && remaining));
        setp(input_.data(), input_.data() + input_.size());
    }
    int_type overflow(int_type c) override {
        drain(ZSTD_e_continue);
        if (!traits_type::eq_int_type(c, traits_type::eof())) {
            *pptr() = traits_type::to_char_type(c);
            pbump(1);
        }
        return traits_type::not_eof(c);
    }

  public:
    explicit ZstdWriteBuffer(std::ostream& target)
        : target_(target), context_(ZSTD_createCCtx_advanced(assetCodecMemory), ZSTD_freeCCtx) {
        if (!context_) {
            throw std::bad_alloc();
        }
        for (const auto parameter : {std::pair{ZSTD_c_compressionLevel, 22},
                                     std::pair{ZSTD_c_windowLog, 23},
                                     std::pair{ZSTD_c_chainLog, 20},
                                     std::pair{ZSTD_c_hashLog, 20},
                                     std::pair{ZSTD_c_nbWorkers, 0},
                                     std::pair{ZSTD_c_checksumFlag, 1}}) {
            if (ZSTD_isError(
                    ZSTD_CCtx_setParameter(context_.get(), parameter.first, parameter.second))) {
                throw std::runtime_error("Cannot configure asset compression");
            }
        }
        setp(input_.data(), input_.data() + input_.size());
    }
    void finish() {
        drain(ZSTD_e_end);
    }
};
class ZstdReadBuffer final : public std::streambuf {
    std::istream& source_;
    std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context_;
    CodecBytes input_{CodecBytes(64 * 1024)}, output_{CodecBytes(64 * 1024)};
    ZSTD_inBuffer in_{};
    std::size_t expected_, produced_ = 0;
    bool finished_ = false;
    int_type underflow() override {
        if (gptr() && gptr() < egptr()) {
            return traits_type::to_int_type(*gptr());
        }
        if (finished_) {
            return traits_type::eof();
        }
        for (;;) {
            if (in_.pos == in_.size) {
                source_.read(input_.data(), std::streamsize(input_.size()));
                const auto n = source_.gcount();
                if (source_.bad()) {
                    throw std::runtime_error("Cannot read compressed asset");
                }
                // Empty input may still flush buffered decompressor output.
                in_ = {input_.data(), std::size_t(n), 0};
            }
            ZSTD_outBuffer out{output_.data(), output_.size(), 0};
            const auto remaining = ZSTD_decompressStream(context_.get(), &out, &in_);
            if (ZSTD_isError(remaining) || out.pos > expected_ - produced_) {
                throw std::runtime_error("Corrupt compressed asset");
            }
            if (remaining && !out.pos && in_.size == 0) {
                throw std::runtime_error("Truncated compressed asset");
            }
            produced_ += out.pos;
            if (!remaining) {
                if (produced_ != expected_ || in_.pos != in_.size ||
                    source_.peek() != std::char_traits<char>::eof() || source_.bad()) {
                    throw std::runtime_error("Compressed asset size/trailing data mismatch");
                }
                finished_ = true;
            }
            if (out.pos) {
                setg(output_.data(), output_.data(), output_.data() + out.pos);
                return traits_type::to_int_type(*gptr());
            }
            if (finished_) {
                return traits_type::eof();
            }
        }
    }

  public:
    ZstdReadBuffer(std::istream& source, std::size_t expected)
        : source_(source), context_(ZSTD_createDCtx_advanced(assetCodecMemory), ZSTD_freeDCtx),
          expected_(expected) {
        if (!context_) {
            throw std::bad_alloc();
        }
        // Match the engine writer's 8 MiB window rather than trusting a file's request.
        if (ZSTD_isError(ZSTD_DCtx_setParameter(context_.get(), ZSTD_d_windowLogMax, 23))) {
            throw std::runtime_error("Cannot bound asset decompression window");
        }
    }
};
} // namespace
namespace {
std::size_t readImageHeader(std::istream& in, std::size_t limit, bool hdr) {
    char magic[8]{};
    unsigned char size[8]{};
    in.read(magic, 8);
    in.read(reinterpret_cast<char*>(size), 8);
    if (!in || std::string(magic, 8) != (hdr ? "LEHZ0001" : "LETZ0001")) {
        throw std::runtime_error("Invalid compressed image header");
    }
    std::uint64_t count = 0;
    for (unsigned i = 0; i < 8; ++i) {
        count |= std::uint64_t(size[i]) << (i * 8);
    }
    if (!count || count > limit || count > (hdr ? 64u : 32u) * 1024 * 1024) {
        throw std::runtime_error("Expanded image asset exceeds byte limit");
    }
    return std::size_t(count);
}
} // namespace
std::size_t compressedImageBytes(const std::filesystem::path& path, std::size_t limit) {
    // Bound both the stored input and advertised output before any allocation.
    const auto stored = std::filesystem::file_size(path);
    if (stored <= 16 || stored > 65u * 1024 * 1024) {
        throw std::runtime_error("Compressed image asset exceeds stored byte limit");
    }
    std::ifstream in(path, std::ios::binary);
    return readImageHeader(in, limit, compressedHDRAsset(path));
}
std::vector<unsigned char> readCompressedImageAsset(const std::filesystem::path& path,
                                                    std::size_t limit) {
    const auto count = compressedImageBytes(path, limit);
    std::ifstream in(path, std::ios::binary);
    if (readImageHeader(in, limit, compressedHDRAsset(path)) != count) {
        throw std::runtime_error("Image asset changed while reading");
    }
    ZstdReadBuffer buffer(in, count);
    std::istream decoded(&buffer);
    decoded.exceptions(std::ios::badbit);
    std::vector<unsigned char> bytes(count);
    decoded.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(count));
    if (decoded.gcount() != std::streamsize(count) ||
        decoded.peek() != std::char_traits<char>::eof() || decoded.bad()) {
        throw std::runtime_error("Corrupt compressed image asset");
    }
    return bytes;
}
namespace {
void writeImageAsset(std::ostream& out, const void* bytes, std::size_t size, bool hdr) {
    if (!size || size > (hdr ? 64u : 32u) * 1024 * 1024) {
        throw std::runtime_error("Encoded image exceeds import byte limit");
    }
    out.write(hdr ? "LEHZ0001" : "LETZ0001", 8);
    for (unsigned i = 0; i < 8; ++i) {
        out.put(char((std::uint64_t(size) >> (i * 8)) & 255));
    }
    ZstdWriteBuffer buffer(out);
    std::ostream compressed(&buffer);
    compressed.exceptions(std::ios::badbit | std::ios::failbit);
    compressed.write(static_cast<const char*>(bytes), std::streamsize(size));
    buffer.finish();
    if (!out) {
        throw std::runtime_error("Cannot write compressed image asset");
    }
}
} // namespace
void writeHDRAsset(std::ostream& out, const void* bytes, std::size_t size) {
    writeImageAsset(out, bytes, size, true);
}
void writeTextureAsset(std::ostream& out, const void* bytes, std::size_t size) {
    writeImageAsset(out, bytes, size, false);
}
std::size_t assetDocumentBytes(const Json& document, std::size_t limit) {
    CountBuffer buffer(limit);
    std::ostream out(&buffer);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    Json::to_cbor(document, nlohmann::detail::output_adapter<char>(out));
    return buffer.count();
}
void writeAssetDocument(std::ostream& out, const Json& document) {
    if (document.is_object() && document.value("format", "") == "LegacyEngineMesh" &&
        document.value("version", 0) == 2 && document.value("compactContainer", false) &&
        document.contains("embeddedAssets") && !document.value("streamedModel", false)) {
        writeChunkedModel(out, document);
        return;
    }
    const auto count = assetDocumentBytes(document, 256 * 1024 * 1024);
    if (!count) {
        throw std::runtime_error("Empty asset document");
    }
    out.write("LEMZ0002", 8);
    for (unsigned i = 0; i < 8; ++i) {
        out.put(char((std::uint64_t(count) >> (8 * i)) & 255));
    }
    ZstdWriteBuffer buffer(out);
    std::ostream compressed(&buffer);
    compressed.exceptions(std::ios::badbit | std::ios::failbit);
    Json::to_cbor(document, nlohmann::detail::output_adapter<char>(compressed));
    buffer.finish();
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
    if (zstandard) {
        // Parse directly from the bounded decompressor. No whole compressed-file
        // or whole expanded-CBOR staging vectors overlap the resulting DOM.
        ZstdReadBuffer buffer(stream, std::size_t(count));
        std::istream decoded(&buffer);
        return Json::from_cbor(decoded, true, true);
    }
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
    LowMemory::ModelAllocationScope modelMemory;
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
    const bool settingsExist = std::filesystem::is_regular_file(settingsFile);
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
    if (settingsExist && !sourceModelAsset(file.generic_string())) {
        sourceDependencies.push_back({settingsFile,
                                      std::filesystem::last_write_time(settingsFile),
                                      std::filesystem::file_size(settingsFile)});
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
    rebaseModelReferences(decoded, file.filename().generic_string(), reference);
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
    const bool retain = document->value("streamedModel", false) || decodedBytes <= 32 * 1024 * 1024;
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
