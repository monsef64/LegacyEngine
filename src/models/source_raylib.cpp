#include "models/source_scene.hpp"
#include <climits>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <unordered_set>
// Keep raylib's public type names private to this translation unit. No raylib
// graphics API or object ever crosses the loader-neutral SourceModels boundary.
namespace RayModels {
#include "cpu_support.h"
}
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "external/stb_image_write.h"

namespace {
struct MaterialInfo {
    std::string name;
    bool transparent = false;
    float normalStrength = 1;
};
struct ClipInfo {
    std::string name;
    float duration = 0;
};
struct Input {
    std::filesystem::path source;
    std::set<std::filesystem::path> dependencies;
    std::unordered_set<void*> files, images;
    std::unordered_set<FILE*> streams;
    std::vector<SourceModels::Texture> textures;
    std::vector<ClipInfo> clips;
    std::vector<MaterialInfo> materials;
    std::string warnings;
    char error[512]{};
    Input* previous = nullptr;
    explicit Input(const std::filesystem::path& path);
    ~Input();
    std::filesystem::path resolve(const char* name) {
        if (!name || !*name) {
            throw std::runtime_error("Empty model companion path");
        }
        std::string uri(name);
        // cgltf decodes external buffer paths itself; image URIs need decoding.
        auto candidate = std::filesystem::u8path(uri);
        if (!candidate.is_absolute()) {
            candidate = source.parent_path() / candidate;
        }
        auto relative = candidate.lexically_normal().lexically_relative(source.parent_path());
        return SourceModels::companion(source, relative.generic_string());
    }
};
thread_local Input* input = nullptr;
Input::Input(const std::filesystem::path& path)
    : source(std::filesystem::absolute(path).lexically_normal()) {
    if (input) {
        throw std::logic_error("Nested raylib source-model import");
    }
    previous = input;
    input = this;
    RayModels::LegacyBeginModelMemory();
}
Input::~Input() {
    for (auto* stream : streams) {
        std::fclose(stream);
    }
    for (auto* file : files) {
        std::free(file);
    }
    for (auto* image : images) {
        stbi_image_free(image);
    }
    RayModels::LegacyEndModelMemory();
    input = previous;
}
void failure(const char* message) {
    if (input && !input->error[0]) {
        std::snprintf(input->error, sizeof(input->error), "%s", message);
    }
}
void validateVoxInput(const std::filesystem::path& source) {
    auto bytes = SourceModels::readFile(source);
    auto word = [&](std::size_t i) {
        if (i > bytes.size() || bytes.size() - i < 4) {
            throw std::runtime_error("Truncated VOX chunk");
        }
        return std::uint32_t(bytes[i]) | (std::uint32_t(bytes[i + 1]) << 8) |
               (std::uint32_t(bytes[i + 2]) << 16) | (std::uint32_t(bytes[i + 3]) << 24);
    };
    if (bytes.size() < 20 || std::memcmp(bytes.data(), "VOX ", 4) ||
        (word(4) != 150 && word(4) != 200) || std::memcmp(bytes.data() + 8, "MAIN", 4) ||
        word(12) != 0 || word(16) != bytes.size() - 20) {
        throw std::runtime_error("Invalid VOX header");
    }
    unsigned x = 0, y = 0, z = 0, models = 0, dimensions = 0;
    bool graph = false;
    for (std::size_t offset = 20; offset < bytes.size();) {
        if (bytes.size() - offset < 12) {
            throw std::runtime_error("Truncated VOX header");
        }
        auto length = word(offset + 4), children = word(offset + 8);
        auto at = offset + 12;
        if (length > bytes.size() - at || children > bytes.size() - at - length) {
            throw std::runtime_error("Truncated VOX payload");
        }
        if (children) {
            throw std::runtime_error("Unsupported nested VOX chunks");
        }
        auto named = [&](const char* name) {
            return std::memcmp(bytes.data() + offset, name, 4) == 0;
        };
        if (named("PACK")) {
            if (length != 4 || word(at) != 1) {
                throw std::runtime_error(
                    "VOX multi-model scenes must be exported as individual models");
            }
        }
        if (named("SIZE")) {
            if (length != 12 || ++dimensions > 1) {
                throw std::runtime_error("Expected one VOX size chunk");
            }
            x = word(at);
            y = word(at + 4);
            z = word(at + 8);
            if (!x || !y || !z || x > 256 || y > 256 || z > 256) {
                throw std::runtime_error("VOX dimensions must be 1..256");
            }
        }
        if (named("XYZI")) {
            if (length < 4 || ++models > 1 || !x || word(at) > (length - 4) / 4 ||
                length != 4ull + word(at) * 4ull) {
                throw std::runtime_error("Invalid VOX voxel chunk");
            }
            for (std::size_t i = at + 4; i < at + length; i += 4) {
                if (bytes[i] >= x || bytes[i + 1] >= y || bytes[i + 2] >= z || bytes[i + 3] == 0) {
                    throw std::runtime_error("Invalid VOX cell");
                }
            }
        }
        if (named("RGBA") && length != 1024) {
            throw std::runtime_error("Invalid VOX palette");
        }
        if (named("nTRN") || named("nGRP") || named("nSHP")) {
            graph = true;
        }
        offset = at + length;
    }
    if (models != 1) {
        throw std::runtime_error("VOX contains no voxel model");
    }
    if (graph) {
        input->warnings +=
            "VOX scene graph transforms are not applied; imported the single local model.\n";
    }
}
SourceModels::Texture captured(RayModels::Texture2D texture) {
    if (!texture.id) {
        return {};
    }
    if (texture.id > input->textures.size()) {
        throw std::runtime_error("Invalid CPU texture handle");
    }
    return input->textures[texture.id - 1];
}
Json matrix(RayModels::Matrix m) {
    return {m.m0,
            m.m1,
            m.m2,
            m.m3,
            m.m4,
            m.m5,
            m.m6,
            m.m7,
            m.m8,
            m.m9,
            m.m10,
            m.m11,
            m.m12,
            m.m13,
            m.m14,
            m.m15};
}
void validatePose(RayModels::Transform p) {
    const float values[]{p.translation.x,
                         p.translation.y,
                         p.translation.z,
                         p.rotation.x,
                         p.rotation.y,
                         p.rotation.z,
                         p.rotation.w,
                         p.scale.x,
                         p.scale.y,
                         p.scale.z};
    for (auto v : values) {
        if (!std::isfinite(v)) {
            throw std::runtime_error("Invalid raylib skeleton/animation transform");
        }
    }
}
void poseJson(Json& dest, RayModels::Transform p) {
    validatePose(p);
    dest["position"] = {p.translation.x, p.translation.y, p.translation.z};
    dest["rotation"] = {p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w};
    dest["scale"] = {p.scale.x, p.scale.y, p.scale.z};
    dest["matrix"] = matrix(RayModels::LegacyPoseMatrix(p));
}
} // namespace

namespace RayModels {
extern "C" {
void LegacyModelError(const char* message) {
    failure(message);
}
void LegacyModelLog(int level, const char* format, ...) {
    if (!input || level < LOG_WARNING) {
        return;
    }
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    try {
        input->warnings += text;
        input->warnings += '\n';
    } catch (...) {
        failure("Cannot allocate model loader diagnostics");
    }
}
void LegacyMaterialMetadata(unsigned int index,
                            const char* name,
                            int transparent,
                            float normalStrength) {
    try {
        if (index >= 4096 || !std::isfinite(normalStrength)) {
            throw std::runtime_error("Invalid model material metadata");
        }
        if (input->materials.size() <= index) {
            input->materials.resize(index + 1);
        }
        input->materials[index] = {name && *name ? name : "Material " + std::to_string(index + 1),
                                   transparent != 0,
                                   std::clamp(normalStrength, 0.f, 4.f)};
    } catch (const std::exception& e) {
        failure(e.what());
    }
}
void LegacyAnimationMetadata(unsigned int index, const char* name, float duration) {
    try {
        if (index >= 256 || !std::isfinite(duration) || duration <= 0 || duration > 86400) {
            throw std::runtime_error("Invalid model animation duration/count");
        }
        if (input->clips.size() <= index) {
            input->clips.resize(index + 1);
        }
        input->clips[index] = {name && *name ? name : "Animation", duration};
        if (input->clips[index].name.size() > 4096) {
            throw std::runtime_error("Model animation name too long");
        }
    } catch (const std::exception& e) {
        failure(e.what());
    }
}
bool IsFileExtension(const char* path, const char* extensions) {
    try {
        const auto ext = AssetManager::extension(path);
        const std::string choices(extensions);
        for (std::size_t start = 0; start < choices.size();) {
            auto end = choices.find(';', start);
            if (ext == choices.substr(start, end == choices.npos ? end : end - start)) {
                return true;
            }
            if (end == choices.npos) {
                break;
            }
            start = end + 1;
        }
    } catch (const std::exception& e) {
        failure(e.what());
    }
    return false;
}
const char* GetDirectoryPath(const char* path) {
    static thread_local std::string directory;
    try {
        directory = std::filesystem::u8path(path).parent_path().generic_string();
        return directory.c_str();
    } catch (const std::exception& e) {
        failure(e.what());
        return "";
    }
}
const char* TextFormat(const char* format, ...) {
    static thread_local char buffer[8192];
    va_list args;
    va_start(args, format);
    const int count = std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (count < 0 || std::size_t(count) >= sizeof(buffer)) {
        failure("Model companion path too long");
    }
    return buffer;
}
unsigned char* LoadFileData(const char* path, int* size) {
    *size = 0;
    try {
        const auto file = input->resolve(path);
        if (AssetManager::extension(input->source) == ".m3d" && file != input->source &&
            !std::filesystem::exists(file)) {
            return nullptr; // M3D probes optional companion names.
        }
        auto bytes = SourceModels::readFile(file);
        if (bytes.size() > INT_MAX) {
            throw std::runtime_error("Model file too large for raylib IO");
        }
        std::unique_ptr<unsigned char, decltype(&std::free)> data(
            static_cast<unsigned char*>(std::malloc(bytes.size() + 1)), std::free);
        if (!data) {
            throw std::bad_alloc();
        }
        if (!bytes.empty()) {
            std::memcpy(data.get(), bytes.data(), bytes.size());
        }
        data.get()[bytes.size()] = 0;
        input->dependencies.insert(file);
        input->files.insert(data.get());
        *size = int(bytes.size());
        return data.release();
    } catch (const std::exception& e) {
        failure(e.what());
        return nullptr;
    }
}
void UnloadFileData(unsigned char* data) {
    if (data) {
        input->files.erase(data);
        std::free(data);
    }
}
char* LoadFileText(const char* path) {
    int size = 0;
    return reinterpret_cast<char*>(LoadFileData(path, &size));
}
void UnloadFileText(char* text) {
    UnloadFileData(reinterpret_cast<unsigned char*>(text));
}
FILE* LegacyOpenModelFile(const char* path) {
    try {
        const auto file = input->resolve(path);
        // Apply the same file/type checks before handing tinyobj a stdio stream.
        const auto checked = SourceModels::readFile(file);
        (void)checked;
#ifdef _WIN32
        FILE* stream = _wfopen(file.c_str(), L"rt");
#else
        FILE* stream = std::fopen(file.c_str(), "rt");
#endif
        if (!stream) {
            throw std::runtime_error("Cannot open model material file");
        }
        std::unique_ptr<FILE, decltype(&std::fclose)> guard(stream, std::fclose);
        input->dependencies.insert(file);
        input->streams.insert(stream);
        return guard.release();
    } catch (const std::exception& e) {
        failure(e.what());
        return nullptr;
    }
}
void LegacyCloseModelFile(FILE* stream) {
    if (stream) {
        input->streams.erase(stream);
        std::fclose(stream);
    }
}
Image LoadImageFromMemory(const char*, const unsigned char* bytes, int size) {
    try {
        int w = 0, h = 0, n = 0;
        if (!stbi_info_from_memory(bytes, size, &w, &h, &n) || w <= 0 || h <= 0 || w > 16384 ||
            h > 16384 || std::uint64_t(w) * h > 16 * 1024 * 1024) {
            throw std::runtime_error("Invalid model texture dimensions");
        }
        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(bytes, size, &w, &h, &n, 4), stbi_image_free);
        if (!pixels) {
            throw std::runtime_error("Cannot decode model texture");
        }
        input->images.insert(pixels.get());
        return {pixels.release(), w, h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    } catch (const std::exception& e) {
        failure(e.what());
        return {};
    }
}
Image LegacyLoadImageURI(const char* base, const char* uri) {
    try {
        std::string decoded;
        auto hex = [](char c) {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        };
        for (std::size_t i = 0; uri[i]; ++i) {
            if (uri[i] == '%') {
                if (!uri[i + 1] || !uri[i + 2] || hex(uri[i + 1]) < 0 || hex(uri[i + 2]) < 0) {
                    throw std::runtime_error("Invalid glTF image URI");
                }
                decoded.push_back(char(hex(uri[i + 1]) * 16 + hex(uri[i + 2])));
                i += 2;
            } else {
                decoded.push_back(uri[i]);
            }
        }
        auto relative = std::filesystem::u8path(decoded);
        if (relative.is_absolute() || decoded.find('\0') != decoded.npos) {
            throw std::runtime_error("glTF image must use a relative companion URI");
        }
        const auto path = (std::filesystem::u8path(base) / relative).generic_string();
        return LoadImage(path.c_str());
    } catch (const std::exception& e) {
        failure(e.what());
        return {};
    }
}
Image LoadImage(const char* path) {
    int size = 0;
    auto* data = LoadFileData(path, &size);
    if (!data) {
        return {};
    }
    auto result = LoadImageFromMemory("", data, size);
    UnloadFileData(data);
    return result;
}
void UnloadImage(Image image) {
    if (!image.data) {
        return;
    }
    if (input->images.erase(image.data)) {
        stbi_image_free(image.data);
    } else {
        LegacyModelFree(image.data); // upstream-created grayscale extraction
    }
}
Color GetImageColor(Image image, int x, int y) {
    auto* p = static_cast<unsigned char*>(image.data);
    const auto offset = std::size_t(y) * image.width + x;
    if (image.format == PIXELFORMAT_UNCOMPRESSED_GRAYSCALE) {
        return {p[offset], p[offset], p[offset], 255};
    }
    if (image.format == PIXELFORMAT_UNCOMPRESSED_GRAY_ALPHA) {
        return {p[offset * 2], p[offset * 2], p[offset * 2], p[offset * 2 + 1]};
    }
    if (image.format == PIXELFORMAT_UNCOMPRESSED_R8G8B8) {
        return {p[offset * 3], p[offset * 3 + 1], p[offset * 3 + 2], 255};
    }
    return {p[offset * 4], p[offset * 4 + 1], p[offset * 4 + 2], p[offset * 4 + 3]};
}
Texture2D LoadTextureFromImage(Image image) {
    try {
        if (!image.data || image.width <= 0 || image.height <= 0 || image.width > 16384 ||
            image.height > 16384 || std::uint64_t(image.width) * image.height > 16 * 1024 * 1024) {
            throw std::runtime_error("Invalid captured model texture");
        }
        SourceModels::Texture texture;
        texture.name = "image.png";
        DocumentBytes rgba(std::size_t(image.width) * image.height * 4);
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const auto color = GetImageColor(image, x, y);
                const auto at = (std::size_t(y) * image.width + x) * 4;
                rgba[at] = color.r;
                rgba[at + 1] = color.g;
                rgba[at + 2] = color.b;
                rgba[at + 3] = color.a;
            }
        }
        int encodedSize = 0;
        std::unique_ptr<unsigned char, decltype(&std::free)> png(
            stbi_write_png_to_mem(
                rgba.data(), image.width * 4, image.width, image.height, 4, &encodedSize),
            std::free);
        if (!png || encodedSize <= 0) {
            throw std::runtime_error("Cannot capture raylib model texture");
        }
        texture.bytes.assign(png.get(), png.get() + encodedSize);
        input->textures.push_back(std::move(texture));
        return {unsigned(input->textures.size()),
                image.width,
                image.height,
                1,
                PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    } catch (const std::exception& e) {
        failure(e.what());
        return {};
    }
}
Texture2D LoadTexture(const char* path) {
    auto image = LoadImage(path);
    if (!image.data) {
        return {};
    }
    auto texture = LoadTextureFromImage(image);
    UnloadImage(image);
    return texture;
}
} // extern C
} // namespace RayModels

namespace SourceModels {
Scene loadRaylib(const std::filesystem::path& source) {
    Input io(source);
    if (AssetManager::extension(source) == ".vox") {
        validateVoxInput(source);
    }
    struct ModelOwner {
        RayModels::Model value{};
        ~ModelOwner() {
            RayModels::UnloadModel(value);
        }
    } model{RayModels::LegacyLoadModel(io.source.generic_string().c_str())};
    if (io.error[0]) {
        throw std::runtime_error(io.error);
    }
    auto& m = model.value;
    if (!m.meshes || m.meshCount <= 0 || m.meshCount > 1024 || !m.materials ||
        m.materialCount <= 0 || m.materialCount > 4096 || m.skeleton.boneCount > 256) {
        throw std::runtime_error("Raylib could not load valid model geometry/materials");
    }
    Scene result;
    result.nodes.push_back(node(source.stem().string()));
    for (unsigned b = 0; b < m.skeleton.boneCount; ++b) {
        if (!m.skeleton.bones || !m.skeleton.bindPose) {
            throw std::runtime_error("Missing raylib skeleton");
        }
        const int parent = m.skeleton.bones[b].parent;
        if (parent < -1 || parent >= int(m.skeleton.boneCount) || parent == int(b)) {
            throw std::runtime_error("Invalid raylib bone parent");
        }
        auto n = node(m.skeleton.bones[b].name, parent < 0 ? 0 : parent + 1);
        auto local = m.skeleton.bindPose[b];
        if (parent >= 0) {
            local = RayModels::LegacyLocalPose(local, m.skeleton.bindPose[parent]);
        }
        poseJson(n, local);
        result.nodes.push_back(std::move(n));
    }
    for (int i = 0; i < m.materialCount; ++i) {
        if (!m.materials[i].maps) {
            throw std::runtime_error("Missing raylib material maps");
        }
        const auto* maps = m.materials[i].maps;
        Material material;
        material.name = std::size_t(i) < io.materials.size() ? io.materials[i].name
                                                             : "Material " + std::to_string(i + 1);
        const auto color = maps[RayModels::MATERIAL_MAP_ALBEDO].color;
        material.values.color = {color.r / 255.f, color.g / 255.f, color.b / 255.f};
        material.values.alpha = color.a / 255.f;
        material.diffuse = captured(maps[RayModels::MATERIAL_MAP_ALBEDO].texture);
        material.normal = captured(maps[RayModels::MATERIAL_MAP_NORMAL].texture);
        const bool transparent =
            std::size_t(i) < io.materials.size() && io.materials[i].transparent;
        if (std::size_t(i) < io.materials.size()) {
            material.values.normalStrength = io.materials[i].normalStrength;
        }
        material.values.shader = transparent || material.values.alpha < 1 ? 2
                                 : !material.normal.name.empty()          ? 1
                                                                          : 0;
        result.materials.push_back(std::move(material));
    }
    std::size_t vertices = 0, triangles = 0;
    for (int i = 0; i < m.meshCount; ++i) {
        const auto& src = m.meshes[i];
        if (!src.vertices || src.vertexCount <= 0 || src.triangleCount <= 0 ||
            std::size_t(src.vertexCount) > maxModelVertices - vertices ||
            std::size_t(src.triangleCount) > maxModelVertices / 3 - triangles) {
            throw std::runtime_error("Raylib model exceeds geometry count limit");
        }
        vertices += src.vertexCount;
        triangles += src.triangleCount;
        if (!src.indices && std::size_t(src.triangleCount) * 3 > std::size_t(src.vertexCount)) {
            throw std::runtime_error("Invalid unindexed raylib mesh");
        }
        Mesh mesh;
        mesh.name = "Mesh " + std::to_string(i + 1);
        int material = m.meshMaterial ? m.meshMaterial[i] : 0;
        if (material < 0 || material >= m.materialCount) {
            throw std::runtime_error("Invalid raylib mesh material");
        }
        mesh.material = unsigned(material);
        if (src.boneIndices || src.boneWeights) {
            if (!src.boneIndices || !src.boneWeights || !m.skeleton.boneCount) {
                throw std::runtime_error("Incomplete raylib skin");
            }
            for (unsigned b = 0; b < m.skeleton.boneCount; ++b) {
                Bone bone;
                bone.node = int(b + 1);
                bone.offset = matrix(RayModels::LegacyInversePose(m.skeleton.bindPose[b]));
                mesh.bones.push_back(std::move(bone));
            }
        }
        bool anyNormal = false, missingNormal = false;
        for (int v = 0; v < src.vertexCount; ++v) {
            mesh.positions.push_back(
                {src.vertices[v * 3], src.vertices[v * 3 + 1], src.vertices[v * 3 + 2]});
            if (src.normals) {
                Vec3 normal{src.normals[v * 3], src.normals[v * 3 + 1], src.normals[v * 3 + 2]};
                mesh.normals.push_back(normal);
                anyNormal |= dot(normal, normal) > 1e-20f;
                missingNormal |= dot(normal, normal) <= 1e-20f;
            }
            mesh.uv.push_back(src.texcoords
                                  ? Vec3{src.texcoords[v * 2], 1 - src.texcoords[v * 2 + 1], 0}
                                  : Vec3{});
            if (!mesh.bones.empty()) {
                for (unsigned j = 0; j < 4; ++j) {
                    float weight = src.boneWeights[v * 4 + j];
                    const auto bone = src.boneIndices[v * 4 + j];
                    if (!std::isfinite(weight) || weight < 0 ||
                        (weight > 0 && bone >= mesh.bones.size())) {
                        throw std::runtime_error("Invalid raylib bone influence");
                    }
                    if (weight > 0) {
                        mesh.bones[bone].weights.push_back({unsigned(v), weight});
                    }
                }
            }
        }
        if (!anyNormal || missingNormal) {
            mesh.normals.clear();
        }
        for (int t = 0; t < src.triangleCount; ++t) {
            std::array<unsigned, 3> face{};
            for (unsigned c = 0; c < 3; ++c) {
                face[c] = src.indices ? src.indices[t * 3 + c] : unsigned(t * 3 + c);
                if (face[c] >= mesh.positions.size()) {
                    throw std::runtime_error("Invalid raylib model index");
                }
            }
            mesh.faces.push_back(face);
        }
        if (src.colors && mesh.bones.empty()) {
            // The runtime has material colors, not a vertex-color channel. Bake
            // flat face colors into material groups (especially voxel palettes).
            std::map<std::uint32_t, Mesh> groups;
            for (const auto& face : mesh.faces) {
                unsigned rgba[4]{};
                for (auto v : face) {
                    for (unsigned c = 0; c < 4; ++c) {
                        rgba[c] += src.colors[v * 4 + c];
                    }
                }
                std::uint32_t key = 0;
                for (unsigned c = 0; c < 4; ++c) {
                    rgba[c] /= 3;
                    key |= rgba[c] << (c * 8);
                }
                auto found = groups.find(key);
                if (found == groups.end()) {
                    if (result.materials.size() >= 4096) {
                        throw std::runtime_error("Vertex-color material group limit exceeded");
                    }
                    Material tinted = result.materials[mesh.material];
                    tinted.values.color = tinted.values.color *
                                          Vec3{rgba[0] / 255.f, rgba[1] / 255.f, rgba[2] / 255.f};
                    tinted.values.alpha *= rgba[3] / 255.f;
                    if (tinted.values.alpha < 1) {
                        tinted.values.shader = 2;
                    }
                    Mesh group;
                    group.name = mesh.name;
                    group.material = unsigned(result.materials.size());
                    result.materials.push_back(std::move(tinted));
                    found = groups.emplace(key, std::move(group)).first;
                }
                auto& out = found->second;
                std::array<unsigned, 3> indices{};
                for (unsigned c = 0; c < 3; ++c) {
                    auto v = face[c];
                    indices[c] = unsigned(out.positions.size());
                    out.positions.push_back(mesh.positions[v]);
                    out.uv.push_back(mesh.uv[v]);
                    if (!mesh.normals.empty()) {
                        out.normals.push_back(mesh.normals[v]);
                    }
                }
                out.faces.push_back(indices);
            }
            for (auto& entry : groups) {
                result.meshes.push_back(std::move(entry.second));
            }
        } else {
            result.meshes.push_back(std::move(mesh));
        }
    }
    struct AnimationOwner {
        RayModels::ModelAnimation* value = nullptr;
        int count = 0;
        ~AnimationOwner() {
            if (value) {
                RayModels::UnloadModelAnimations(value, count);
            }
        }
    } animations;
    animations.value =
        RayModels::LegacyLoadAnimations(io.source.generic_string().c_str(), &animations.count);
    if (io.error[0]) {
        throw std::runtime_error(io.error);
    }
    if (animations.count < 0 || animations.count > 256 || (animations.count && !animations.value)) {
        throw std::runtime_error("Invalid raylib animation array");
    }
    const bool m3d = AssetManager::extension(source) == ".m3d";
    for (int a = 0; a < animations.count; ++a) {
        const auto& clip = animations.value[a];
        if (std::size_t(a) >= io.clips.size() || clip.boneCount != m.skeleton.boneCount ||
            clip.keyframeCount <= 0 || !clip.keyframePoses) {
            throw std::runtime_error("Invalid raylib animation metadata/poses");
        }
        Json channels = Json::array();
        for (unsigned b = 0; b < clip.boneCount; ++b) {
            Json channel = {{"node", b + 1},
                            {"positions", Json::array()},
                            {"rotations", Json::array()},
                            {"scales", Json::array()}};
            for (int k = 0; k < clip.keyframeCount; ++k) {
                if (!clip.keyframePoses[k]) {
                    throw std::runtime_error("Missing raylib animation pose");
                }
                const auto& p = clip.keyframePoses[k][b];
                validatePose(p);
                const float time = std::min(io.clips[a].duration, k * (m3d ? .017f : 1.f / 60));
                channel["positions"].push_back(
                    {time, p.translation.x, p.translation.y, p.translation.z});
                channel["rotations"].push_back(
                    {time, p.rotation.x, p.rotation.y, p.rotation.z, p.rotation.w});
                channel["scales"].push_back({time, p.scale.x, p.scale.y, p.scale.z});
            }
            channels.push_back(std::move(channel));
        }
        result.animations.push_back({{"name", io.clips[a].name},
                                     {"duration", io.clips[a].duration},
                                     {"channels", std::move(channels)}});
    }
    result.dependencies = std::move(io.dependencies);
    result.warnings = std::move(io.warnings);
    return result;
}
} // namespace SourceModels
