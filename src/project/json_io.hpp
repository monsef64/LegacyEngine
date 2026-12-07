#pragma once
#include "../../third_party/json/json.hpp"
#include "assets/subasset.hpp"
#include "memory/model_allocation_scope.hpp"
#include "memory/tracked_allocator.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <vector>
template <class T> using JsonAllocator = LowMemory::TrackedAllocator<T, LowMemory::Tag::Documents>;
// Keep std::string at the API boundary; object/array/value and binary backing
// uses the shared document budget. Character buffers require separate coverage.
using Json = nlohmann::basic_json<std::map,
                                  std::vector,
                                  std::string,
                                  bool,
                                  std::int64_t,
                                  std::uint64_t,
                                  double,
                                  JsonAllocator,
                                  nlohmann::adl_serializer,
                                  std::vector<std::uint8_t, JsonAllocator<std::uint8_t>>>;
// SIMD-accelerated parsing; serialization and the editable DOM retain Json.
Json parseJson(const std::string& text, std::size_t limit = 16 * 1024 * 1024);
// Bounded seekable text input with charged input/parser overlap.
Json readJsonText(std::istream& stream, std::size_t limit);
Json readCompressedMesh(std::istream& stream, std::size_t limit, bool zstandard = false);
// Shared immutable container snapshot avoids decompressing/parsing the complete
// model for each embedded material, image, animation and mesh request.
Json decodeSourceModel(const std::filesystem::path& source, bool cookForStreaming = false);
std::set<std::filesystem::path> modelSourceDependencies(const std::filesystem::path& source);
std::shared_ptr<const Json> readModelContainer(const std::filesystem::path& path,
                                               const std::string& reference = {});
void invalidateModelContainer();
// Drop only the optional retained DOM; outstanding immutable readers remain valid.
void releaseModelContainerCache();
// Level 22 with bounded match tables/window and no worker multiplication.
using DocumentBytes = std::vector<unsigned char, JsonAllocator<unsigned char>>;
template <class T> using DocumentArray = std::vector<T, JsonAllocator<T>>;
template <class Key, class Value>
using DocumentMap =
    std::map<Key, Value, std::less<Key>, JsonAllocator<std::pair<const Key, Value>>>;

DocumentBytes compressAssetZstd(const void* data, std::size_t size);
// Count CBOR bytes through a bounded sink; never allocate a serialization copy.
std::size_t assetDocumentBytes(const Json& document, std::size_t limit);
void writeAssetDocument(std::ostream& out, const Json& document);
// Random-access model envelope: bounded manifest plus independent compressed members.
Json readChunkedModel(const std::filesystem::path& path);
void writeChunkedModel(std::ostream& out, const Json& document);
void rebaseModelReferences(Json& document, const std::string& old, const std::string& reference);
std::shared_ptr<const Json> readModelMember(const std::filesystem::path& path,
                                            const std::string& reference,
                                            const std::string& member,
                                            std::size_t limit = 256 * 1024 * 1024);

inline bool modelDocumentPath(const std::filesystem::path& path) {
    const auto ext = assetContainerPath(path).extension().string();
    return embeddedAsset(path.generic_string()) || sourceModelAsset(path.generic_string()) ||
           ext == ".mesh" || ext == ".model" || ext == ".lemesh" || ext == ".leanim";
}
inline Json readJsonFile(const std::filesystem::path& path,
                         std::size_t limit,
                         const std::string& reference = {}) {
    LowMemory::ModelAllocationScope modelMemory(modelDocumentPath(path));
    if (embeddedAsset(path.generic_string())) {
        return *readModelMember(assetContainerPath(path),
                                reference.empty() ? ""
                                                  : assetContainerPath(reference).generic_string(),
                                embeddedAssetName(path.generic_string()),
                                limit);
    }
    if (sourceModelAsset(path.generic_string())) {
        return *readModelContainer(path, reference);
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot read JSON file");
    }
    char magic[8]{};
    in.read(magic, 8);
    if (in.gcount() == 8 && std::string(magic, 8) == "LEMC0001") {
        auto root = readChunkedModel(path);
        assetDocumentBytes(root, limit);
        return root;
    }
    if (std::filesystem::file_size(path) > limit) {
        throw std::runtime_error("JSON file exceeds size limit");
    }
    if (in.gcount() == 8 &&
        (std::string(magic, 8) == "LEMZ0001" || std::string(magic, 8) == "LEMZ0002" ||
         std::string(magic, 8) == "TERZ0001")) {
        return readCompressedMesh(
            in, limit, magic[7] == '2' || std::string(magic, 8) == "TERZ0001");
    }
    in.clear();
    in.seekg(0);
    return readJsonText(in, limit);
}
// LEHZ0001 / LETZ0001: original encoded image bytes in a bounded, checksummed Zstd stream.
std::size_t compressedImageBytes(const std::filesystem::path& path, std::size_t limit);
std::vector<unsigned char> readCompressedImageAsset(const std::filesystem::path& path,
                                                    std::size_t limit);
void writeHDRAsset(std::ostream& out, const void* bytes, std::size_t size);
void writeTextureAsset(std::ostream& out, const void* bytes, std::size_t size);
// Encoded image bytes from a regular asset or a bounded packed model member.
inline std::vector<unsigned char> readAssetBytes(const std::filesystem::path& path,
                                                 std::size_t limit) {
    if (!embeddedAsset(path.generic_string()) && compressedImageAsset(path)) {
        return readCompressedImageAsset(path, limit);
    }
    if (embeddedAsset(path.generic_string())) {
        const auto doc = readJsonFile(path, limit * 2 + 1024);
        if (doc.value("format", "") == "LegacyEngineImage" && doc.contains("bytes")) {
            if (!doc.at("bytes").is_binary() || doc.at("bytes").get_binary().size() > limit) {
                throw std::runtime_error("Invalid packed image bytes");
            }
            const auto& bytes = doc.at("bytes").get_binary();
            return {bytes.begin(), bytes.end()};
        }
        if (doc.value("format", "") != "LegacyEngineImage" || !doc.at("hex").is_string()) {
            throw std::runtime_error("Invalid packed image");
        }
        const auto& hex = doc.at("hex").get_ref<const std::string&>();
        if (hex.size() % 2 || hex.size() / 2 > limit) {
            throw std::runtime_error("Packed image exceeds limit");
        }
        auto digit = [](char c) -> unsigned {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            throw std::runtime_error("Invalid packed image encoding");
        };
        std::vector<unsigned char> bytes(hex.size() / 2);
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            bytes[i] = (digit(hex[i * 2]) << 4) | digit(hex[i * 2 + 1]);
        }
        releaseModelContainerCache();
        return bytes;
    }
    const auto size = std::filesystem::file_size(path);
    if (size > limit) {
        throw std::runtime_error("Asset exceeds byte limit");
    }
    std::ifstream input(path, std::ios::binary);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    input.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(size));
    if (!input || input.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("Cannot read asset bytes");
    }
    return bytes;
}
inline void writeJsonFile(const std::filesystem::path& path, const Json& document) {
    LowMemory::ModelAllocationScope modelMemory(modelDocumentPath(path));
    invalidateModelContainer();
    if (document.is_object() && document.value("streamedModel", false)) {
        throw std::runtime_error(
            "Streamed model containers are read-only; reconvert the source to change them");
    }
    if (embeddedAsset(path.generic_string())) {
        const auto container = assetContainerPath(path);
        if (sourceModelAsset(container.generic_string())) {
            throw std::runtime_error(
                "Source-model subassets are read-only; save a standalone asset to edit");
        }
        auto root = readJsonFile(container, 256 * 1024 * 1024);
        if (root.value("streamedModel", false)) {
            throw std::runtime_error(
                "Streamed model members are read-only; save a standalone asset to edit");
        }
        const auto member = embeddedAssetName(path.generic_string());
        if (!root.at("embeddedAssets").contains(member)) {
            throw std::runtime_error("Missing embedded asset");
        }
        root["embeddedAssets"][member] = document;
        if (assetDocumentBytes(root, 256 * 1024 * 1024) > 256 * 1024 * 1024) {
            throw std::runtime_error("Packed model exceeds size limit");
        }
        writeJsonFile(container, root);
        return;
    }
    if (sourceModelAsset(path.generic_string())) {
        throw std::runtime_error(
            "Source models are read-only; edit the original in its authoring tool");
    }
    std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try {
        std::ofstream out(temp, std::ios::binary);
        const auto extension = path.extension().string();
        if (extension == ".mesh" || extension == ".model" || extension == ".lemesh" ||
            extension == ".leanim" || extension == ".terrain" || extension == ".mat" ||
            extension == ".prefab" || extension == ".controller") {
            writeAssetDocument(out, document);
        } else {
            out << document.dump() << '\n';
        }
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot write JSON file");
        }
        std::filesystem::rename(temp, path);
    } catch (...) {
        std::error_code ec;
        std::filesystem::remove(temp, ec);
        throw;
    }
}
