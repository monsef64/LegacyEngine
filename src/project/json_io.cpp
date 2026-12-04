#include "project/json_io.hpp"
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
Json parseJson(const std::string& text, std::size_t limit) {
    if (text.size() > limit) {
        throw std::runtime_error("JSON exceeds configured size limit");
    }
    try {
        // Do not pin the largest imported document's padded input/tape in every
        // worker thread for its lifetime. The returned DOM owns its values.
        simdjson::dom::parser parser;
        auto document = parser.parse(text);
        return convert(document.value(), 0);
    } catch (const simdjson::simdjson_error& e) {
        throw std::runtime_error(std::string("Invalid JSON: ") + e.what());
    }
}

// Mesh envelope: magic, little-endian CBOR byte count, then a compressed stream (v1 zlib, v2
// Zstandard). Limits are applied before allocation and checked again after inflation.
#include <zlib.h>
#include <zstd.h>
std::vector<unsigned char> compressAssetZstd(const void* data, std::size_t size) {
    std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> context(ZSTD_createCCtx(), ZSTD_freeCCtx);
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
    std::vector<unsigned char> packed(ZSTD_compressBound(size));
    const auto count = ZSTD_compress2(context.get(), packed.data(), packed.size(), data, size);
    if (ZSTD_isError(count)) {
        throw std::runtime_error("Zstandard asset compression failed");
    }
    packed.resize(count);
    return packed;
}
void writeAssetDocument(std::ostream& out, const Json& document) {
    const auto plain = Json::to_cbor(document);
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
    std::vector<unsigned char> packed{std::istreambuf_iterator<char>(stream),
                                      std::istreambuf_iterator<char>()};
    if (packed.empty() || packed.size() > limit) {
        throw std::runtime_error("Invalid compressed mesh size");
    }
    std::vector<unsigned char> plain(std::size_t(count), 0);
    if (zstandard) {
        const auto length =
            ZSTD_decompress(plain.data(), plain.size(), packed.data(), packed.size());
        if (ZSTD_isError(length) || length != count) {
            throw std::runtime_error("Corrupt Zstandard mesh");
        }
        return Json::from_cbor(plain, true, true);
    }
    uLongf length = uLongf(count);
    if (uncompress(plain.data(), &length, packed.data(), uLong(packed.size())) != Z_OK ||
        length != count) {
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
