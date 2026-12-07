#include "models/model_buffers.hpp"
#include "models/model_pose.hpp"
#include "project/json_io.hpp"
#include <algorithm>
#include <limits>
#include <streambuf>

namespace {
constexpr std::uint64_t manifestLimit = 16 * 1024 * 1024;
constexpr std::uint64_t memberLimit = 256 * 1024 * 1024;
constexpr std::uint64_t maxMembers = 10000;
void put64(std::ostream& out, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) {
        out.put(char(value >> (8 * i)));
    }
}
std::uint64_t get64(std::istream& in) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const auto c = in.get();
        if (c == std::char_traits<char>::eof()) {
            throw std::runtime_error("Truncated model index");
        }
        value |= std::uint64_t(static_cast<unsigned char>(c)) << (8 * i);
    }
    return value;
}
struct Range {
    std::uint64_t offset, size;
};
struct Index {
    Range manifest;
    DocumentArray<Range> members;
};
Index readIndex(std::ifstream& in) {
    in.seekg(0, std::ios::end);
    const auto end = in.tellg();
    if (end < std::streamoff(24)) {
        throw std::runtime_error("Truncated model container");
    }
    const auto fileBytes = std::uint64_t(end);
    in.seekg(0);
    char magic[8];
    in.read(magic, 8);
    if (!in || std::string(magic, 8) != "LEMC0001") {
        throw std::runtime_error("Invalid chunked model");
    }
    const auto manifestBytes = get64(in), count = get64(in);
    if (!count || count > maxMembers || !manifestBytes || manifestBytes > manifestLimit) {
        throw std::runtime_error("Invalid model index limits");
    }
    Index index{{24 + count * 16, manifestBytes}, {}};
    if (index.manifest.offset > fileBytes || manifestBytes > fileBytes - index.manifest.offset) {
        throw std::runtime_error("Invalid model manifest range");
    }
    auto next = index.manifest.offset + manifestBytes;
    index.members.reserve(std::size_t(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto offset = get64(in), bytes = get64(in);
        if (offset != next || bytes < 16 || bytes > memberLimit || offset > fileBytes ||
            bytes > fileBytes - offset) {
            throw std::runtime_error("Invalid model member range");
        }
        index.members.push_back({offset, bytes});
        next += bytes;
    }
    if (next != fileBytes) {
        throw std::runtime_error("Trailing model container data");
    }
    return index;
}
// A seekable view, not a copied stringstream. Codec code cannot read another
// member's bytes, even if a corrupt frame advertises a larger expanded size.
class RangeBuffer final : public std::streambuf {
    std::ifstream& file_;
    Range range_;
    std::uint64_t position_ = 0;
    int_type underflow() override {
        if (position_ >= range_.size) {
            return traits_type::eof();
        }
        file_.clear();
        file_.seekg(std::streamoff(range_.offset + position_));
        const auto c = file_.get();
        if (c == std::char_traits<char>::eof()) {
            throw std::runtime_error("Truncated model member");
        }
        return c;
    }
    int_type uflow() override {
        const auto c = underflow();
        if (!traits_type::eq_int_type(c, traits_type::eof())) {
            ++position_;
        }
        return c;
    }
    std::streamsize xsgetn(char* out, std::streamsize n) override {
        if (n <= 0) {
            return 0;
        }
        const auto size = std::min<std::uint64_t>(std::uint64_t(n), range_.size - position_);
        file_.clear();
        file_.seekg(std::streamoff(range_.offset + position_));
        file_.read(out, std::streamsize(size));
        if (std::uint64_t(file_.gcount()) != size) {
            throw std::runtime_error("Truncated model member");
        }
        position_ += size;
        return std::streamsize(size);
    }
    pos_type seekoff(off_type offset,
                     std::ios_base::seekdir direction,
                     std::ios_base::openmode mode) override {
        if (!(mode & std::ios::in)) {
            return pos_type(off_type(-1));
        }
        const auto base = direction == std::ios::beg   ? 0
                          : direction == std::ios::end ? range_.size
                                                       : position_;
        if ((offset < 0 && std::uint64_t(-(offset + 1)) + 1 > base) ||
            (offset >= 0 && std::uint64_t(offset) > range_.size - base)) {
            return pos_type(off_type(-1));
        }
        position_ =
            offset < 0 ? base - (std::uint64_t(-(offset + 1)) + 1) : base + std::uint64_t(offset);
        return pos_type(off_type(position_));
    }
    pos_type seekpos(pos_type position, std::ios_base::openmode mode) override {
        return seekoff(off_type(position), std::ios::beg, mode);
    }

  public:
    RangeBuffer(std::ifstream& file, Range range) : file_(file), range_(range) {}
};
Json readRange(std::ifstream& file, Range range, std::size_t limit) {
    RangeBuffer buffer(file, range);
    std::istream input(&buffer);
    char magic[8];
    input.read(magic, 8);
    if (!input || std::string(magic, 8) != "LEMZ0002") {
        throw std::runtime_error("Invalid model member codec");
    }
    return readCompressedMesh(input, limit, true);
}
} // namespace

void rebaseModelReferences(Json& document, const std::string& old, const std::string& reference) {
    if (reference.empty() || old == reference) {
        return;
    }
    auto remap = [&](auto&& self, Json& value) -> void {
        if (value.is_string()) {
            const auto& text = value.get_ref<const std::string&>();
            if (text == old || text.compare(0, old.size() + 1, old + "#") == 0) {
                value = reference + text.substr(old.size());
            }
        } else if (value.is_object() || value.is_array()) {
            for (auto it = value.begin(); it != value.end(); ++it) {
                if (!value.is_object() || it.key() != "referenceBase") {
                    self(self, it.value());
                }
            }
        }
    };
    remap(remap, document);
    if (document.contains("subAssetNames")) {
        Json labels = Json::object();
        for (auto it = document.at("subAssetNames").begin();
             it != document.at("subAssetNames").end();
             ++it) {
            auto name = it.key();
            if (name.compare(0, old.size() + 1, old + "#") == 0) {
                name = reference + name.substr(old.size());
            }
            labels[name] = it.value();
        }
        document["subAssetNames"] = std::move(labels);
    }
}

Json readChunkedModel(const std::filesystem::path& path) {
    LowMemory::ModelAllocationScope modelMemory;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot read chunked model");
    }
    const auto index = readIndex(in);
    auto root = readRange(in, index.manifest, manifestLimit);
    if (root.value("format", "") != "LegacyEngineMesh" || root.at("version") != 2 ||
        !root.value("streamedModel", false) || !root.at("embeddedAssets").is_object() ||
        root.at("embeddedAssets").size() != index.members.size()) {
        throw std::runtime_error("Invalid model manifest");
    }
    std::size_t i = 0;
    for (const auto& child : root.at("embeddedAssets")) {
        if (child.at("streamedMember").get<std::size_t>() != i++) {
            throw std::runtime_error("Invalid model member index");
        }
    }
    rebaseModelReferences(
        root, root.at("referenceBase").get<std::string>(), path.filename().generic_string());
    return root;
}

std::shared_ptr<const Json> readModelMember(const std::filesystem::path& path,
                                            const std::string& reference,
                                            const std::string& member,
                                            std::size_t limit) {
    LowMemory::ModelAllocationScope modelMemory;
    auto root = readModelContainer(path, reference);
    const auto* child = &root->at("embeddedAssets").at(member);
    if (!root->value("streamedModel", false)) {
        assetDocumentBytes(*child, limit);
        return std::shared_ptr<const Json>(std::move(root), child);
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot read model member");
    }
    const auto index = readIndex(in);
    const auto id = child->at("streamedMember").get<std::size_t>();
    if (id >= index.members.size()) {
        throw std::runtime_error("Invalid model member index");
    }
    auto document = readRange(in, index.members[id], std::min<std::size_t>(limit, memberLimit));
    rebaseModelReferences(document,
                          root->at("referenceBase").get<std::string>(),
                          reference.empty() ? path.filename().generic_string() : reference);
    return std::make_shared<const Json>(std::move(document));
}

void writeChunkedModel(std::ostream& out, const Json& document) {
    LowMemory::ModelAllocationScope modelMemory;
    const auto& children = document.at("embeddedAssets");
    if (!children.is_object() || children.empty() || children.size() > maxMembers) {
        throw std::runtime_error("Invalid model member count");
    }
    const auto start = out.tellp();
    if (start != std::streampos(0)) {
        throw std::runtime_error("Chunked model requires an empty seekable file");
    }
    Json root = Json::object();
    for (auto it = document.begin(); it != document.end(); ++it) {
        if (it.key() != "embeddedAssets") {
            root[it.key()] = it.value();
        }
    }
    root["streamedModel"] = true;
    std::string referenceBase;
    for (const auto& child : children) {
        if (child.contains("settings")) {
            referenceBase = child.at("settings").get<std::string>();
            break;
        }
    }
    if (referenceBase.empty()) {
        throw std::runtime_error("Model container has no reference base");
    }
    root["referenceBase"] = referenceBase;
    auto& metadata = root["embeddedAssets"] = Json::object();
    const auto globals =
        document.contains("nodes") ? modelGlobalPose(document, -1, 0) : std::vector<Mat4>{};
    const bool staticScene = !document.contains("animations") || document.at("animations").empty();
    std::size_t id = 0;
    for (auto it = children.begin(); it != children.end(); ++it) {
        Json child = Json::object();
        for (auto field = it.value().begin(); field != it.value().end(); ++field) {
            if (field.key() != "vertices" && field.key() != "indices" && field.key() != "weights" &&
                field.key() != "hex" && field.key() != "bytes") {
                child[field.key()] = field.value();
            }
        }
        if (it.value().contains("vertices")) {
            const ModelBuffers::Vertices vertices(it.value());
            child["vertexCount"] = vertices.size();
            if (staticScene && (!it.value().contains("bones") || it.value().at("bones").empty())) {
                Vec3 low{}, high{};
                const auto node = it.value().value("node", -1);
                if (node >= 0 && std::size_t(node) >= globals.size()) {
                    throw std::runtime_error("Invalid mesh node");
                }
                for (std::size_t v = 0; v < vertices.size(); ++v) {
                    auto p = vertices.at(v).position;
                    if (node >= 0) {
                        p = modelPoint(globals[node], p);
                    }
                    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                        throw std::runtime_error("Invalid mesh bounds");
                    }
                    if (!v) {
                        low = high = p;
                    } else {
                        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                        high = {
                            std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                    }
                }
                child["boundsMin"] = {low.x, low.y, low.z};
                child["boundsMax"] = {high.x, high.y, high.z};
            }
        }
        child["streamedMember"] = id++;
        metadata[it.key()] = std::move(child);
    }
    assetDocumentBytes(root, manifestLimit);
    out.write("LEMC0001", 8);
    put64(out, 0);
    put64(out, children.size());
    for (std::size_t i = 0; i < children.size(); ++i) {
        put64(out, 0);
        put64(out, 0);
    }
    const auto manifestStart = out.tellp();
    // streamedModel prevents recursive chunking of the manifest itself.
    writeAssetDocument(out, root);
    const auto manifestEnd = out.tellp();
    if (!out || manifestEnd < manifestStart ||
        std::uint64_t(manifestEnd - manifestStart) > manifestLimit) {
        throw std::runtime_error("Model manifest exceeds size limit");
    }
    DocumentArray<Range> ranges;
    ranges.reserve(children.size());
    for (const auto& child : children) {
        const auto begin = out.tellp();
        writeAssetDocument(out, child);
        const auto end = out.tellp();
        if (!out || end < begin || std::uint64_t(end - begin) > memberLimit) {
            throw std::runtime_error("Cannot write model member");
        }
        ranges.push_back({std::uint64_t(begin), std::uint64_t(end - begin)});
    }
    const auto end = out.tellp();
    out.seekp(8);
    put64(out, std::uint64_t(manifestEnd - manifestStart));
    out.seekp(24);
    for (const auto& range : ranges) {
        put64(out, range.offset);
        put64(out, range.size);
    }
    out.seekp(end);
    if (!out) {
        throw std::runtime_error("Cannot finalize model index");
    }
}
