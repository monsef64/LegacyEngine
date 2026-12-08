#include "models/source_scene.hpp"
#include <algorithm>
#include <assimp/IOStream.hpp>
#include <assimp/IOSystem.hpp>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
namespace SourceModels {
namespace {
// Assimp 5.4's glTF buffer reader passes URI paths to IOSystem unchanged.
// Decode before sandbox validation, so encoded separators/escapes cannot bypass it.
std::string companionName(const std::filesystem::path& source, std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    const auto ext = AssetManager::extension(source);
    if (ext != ".gltf" && ext != ".glb") {
        return name;
    }
    auto hex = [](char c) -> int {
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
    std::string decoded;
    decoded.reserve(name.size());
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '%' && i + 2 < name.size() && hex(name[i + 1]) >= 0 &&
            hex(name[i + 2]) >= 0) {
            decoded.push_back(char(hex(name[i + 1]) * 16 + hex(name[i + 2])));
            i += 2;
        } else {
            decoded.push_back(name[i]);
        }
    }
    return decoded;
}
class Stream final : public Assimp::IOStream {
    DocumentBytes bytes;
    size_t cursor = 0;

  public:
    explicit Stream(DocumentBytes value) : bytes(std::move(value)) {}
    size_t Read(void* out, size_t size, size_t count) override {
        if (!size) {
            return 0;
        }
        count = std::min(count, (bytes.size() - cursor) / size);
        if (count) {
            std::memcpy(out, bytes.data() + cursor, size * count);
        }
        cursor += size * count;
        return count;
    }
    size_t Write(const void*, size_t, size_t) override {
        return 0;
    }
    aiReturn Seek(size_t offset, aiOrigin origin) override {
        size_t next = 0;
        if (origin == aiOrigin_SET) {
            next = offset;
        } else if (origin == aiOrigin_CUR) {
            if (offset > bytes.size() - cursor) {
                return aiReturn_FAILURE;
            }
            next = cursor + offset;
        } else if (origin == aiOrigin_END) {
            if (offset > bytes.size()) {
                return aiReturn_FAILURE;
            }
            next = bytes.size() - offset;
        } else {
            return aiReturn_FAILURE;
        }
        if (next > bytes.size()) {
            return aiReturn_FAILURE;
        }
        cursor = next;
        return aiReturn_SUCCESS;
    }
    size_t Tell() const override {
        return cursor;
    }
    size_t FileSize() const override {
        return bytes.size();
    }
    void Flush() override {}
};
class Files final : public Assimp::IOSystem {
    std::filesystem::path source;
    Scene& scene;
    std::filesystem::path resolve(const char* name) const {
        std::string normalized = name;
        std::replace(normalized.begin(), normalized.end(), '\\', '/');
        auto path = std::filesystem::u8path(normalized);
        if (path == source) {
            return source;
        }
        // Decode only the companion portion, not the source directory itself.
        if (path.is_absolute()) {
            path = path.lexically_relative(source.parent_path());
        }
        return companion(source, companionName(source, path.generic_string()));
    }

  public:
    Files(std::filesystem::path value, Scene& output) : source(std::move(value)), scene(output) {}
    bool Exists(const char* name) const override {
        try {
            auto path = resolve(name);
            return !std::filesystem::is_symlink(path) && std::filesystem::is_regular_file(path);
        } catch (const std::bad_alloc&) {
            throw;
        } catch (...) {
            return false;
        }
    }
    char getOsSeparator() const override {
        return '/';
    }
    Assimp::IOStream* Open(const char* name, const char* mode = "rb") override {
        if (!mode || mode[0] != 'r' || std::strchr(mode, '+')) {
            return nullptr;
        }
        auto path = resolve(name);
        if (!std::filesystem::exists(path)) {
            return nullptr;
        }
        auto bytes = readFile(path);
        scene.dependencies.insert(path);
        return new Stream(std::move(bytes));
    }
    void Close(Assimp::IOStream* stream) override {
        delete stream;
    }
};
Vec3 vector(const aiVector3D& v) {
    return {v.x, v.y, v.z};
}
} // namespace
Scene loadAssimp(const std::filesystem::path& input) {
    const auto source = std::filesystem::absolute(input).lexically_normal();
    Scene result;
    Assimp::Importer importer;
    importer.SetIOHandler(new Files(source, result));
    importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE,
                                aiPrimitiveType_POINT | aiPrimitiveType_LINE);
    const auto* scene = importer.ReadFile(
        source.string(),
        aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_ValidateDataStructure |
            aiProcess_SortByPType | aiProcess_PopulateArmatureData | aiProcess_TransformUVCoords);
    if (!scene || !scene->mRootNode || !scene->HasMeshes()) {
        throw std::runtime_error(std::string("Assimp import failed: ") + importer.GetErrorString());
    }
    if (scene->mNumMeshes > 1024 || scene->mNumMaterials > 4096 || scene->mNumAnimations > 256) {
        throw std::runtime_error("Model scene count limit exceeded");
    }
    auto matrix = [](const aiMatrix4x4& m) {
        Json a = Json::array();
        for (int c = 0; c < 4; ++c) {
            for (int r = 0; r < 4; ++r) {
                a.push_back(m[r][c]);
            }
        }
        return a;
    };
    Json& nodes = result.nodes;
    DocumentMap<std::string, int> nodeIds;
    DocumentMap<const aiNode*, int> nodePointers;
    DocumentArray<std::pair<unsigned, int>> meshNodes;
    auto visit = [&](auto&& self, const aiNode* node, int parent) -> void {
        if (nodes.size() >= 4096) {
            throw std::runtime_error("Model exceeds 4096 skeleton nodes");
        }
        int id = int(nodes.size());
        nodeIds.emplace(node->mName.C_Str(), id);
        nodePointers[node] = id;
        aiVector3D scale, pos;
        aiQuaternion rot;
        node->mTransformation.Decompose(scale, rot, pos);
        nodes.push_back({{"name", node->mName.C_Str()},
                         {"parent", parent},
                         {"matrix", matrix(node->mTransformation)},
                         {"position", {pos.x, pos.y, pos.z}},
                         {"rotation", {rot.x, rot.y, rot.z, rot.w}},
                         {"scale", {scale.x, scale.y, scale.z}}});
        for (unsigned i = 0; i < node->mNumMeshes; ++i) {
            if (meshNodes.size() >= 1024) {
                throw std::runtime_error("Too many mesh instances");
            }
            meshNodes.push_back({node->mMeshes[i], id});
        }
        for (unsigned i = 0; i < node->mNumChildren; ++i) {
            self(self, node->mChildren[i], id);
        }
    };
    visit(visit, scene->mRootNode, -1);
    Json& animations = result.animations;
    std::size_t keyCount = 0;
    for (unsigned i = 0; i < scene->mNumAnimations; ++i) {
        const auto* a = scene->mAnimations[i];
        if (a->mNumMeshChannels || a->mNumMorphMeshChannels) {
            throw std::runtime_error("Mesh/morph animation is unsupported");
        }
        double rate = a->mTicksPerSecond > 0 ? a->mTicksPerSecond : 25;
        double duration = a->mDuration / rate;
        if (!std::isfinite(duration) || duration <= 0 || duration > 86400) {
            throw std::runtime_error("Invalid model animation duration");
        }
        Json channels = Json::array();
        for (unsigned c = 0; c < a->mNumChannels; ++c) {
            const auto* ch = a->mChannels[c];
            auto found = nodeIds.find(ch->mNodeName.C_Str());
            if (found == nodeIds.end()) {
                throw std::runtime_error("Animation references missing node");
            }
            keyCount += size_t(ch->mNumPositionKeys) + ch->mNumRotationKeys + ch->mNumScalingKeys;
            if (keyCount > 1000000) {
                throw std::runtime_error("Model animation key limit exceeded");
            }
            Json positions = Json::array(), rotations = Json::array(), scales = Json::array();
            for (unsigned k = 0; k < ch->mNumPositionKeys; ++k) {
                auto v = ch->mPositionKeys[k];
                positions.push_back({v.mTime / rate, v.mValue.x, v.mValue.y, v.mValue.z});
            }
            for (unsigned k = 0; k < ch->mNumRotationKeys; ++k) {
                auto v = ch->mRotationKeys[k];
                rotations.push_back(
                    {v.mTime / rate, v.mValue.x, v.mValue.y, v.mValue.z, v.mValue.w});
            }
            for (unsigned k = 0; k < ch->mNumScalingKeys; ++k) {
                auto v = ch->mScalingKeys[k];
                scales.push_back({v.mTime / rate, v.mValue.x, v.mValue.y, v.mValue.z});
            }
            channels.push_back({{"node", found->second},
                                {"positions", positions},
                                {"rotations", rotations},
                                {"scales", scales}});
        }
        animations.push_back({{"name", a->mName.length ? a->mName.C_Str() : "Animation"},
                              {"duration", duration},
                              {"channels", channels}});
    }

    auto texture = [&](const aiMaterial* material, aiTextureType type) {
        Texture output;
        aiString name;
        unsigned uv = 0;
        aiTextureMapping mapping = aiTextureMapping_UV;
        if (material->GetTexture(type, 0, &name, &mapping, &uv) != AI_SUCCESS) {
            return output;
        }
        if (uv != 0 || mapping != aiTextureMapping_UV) {
            result.warnings +=
                std::string("Skipped texture with unsupported UV mapping: ") + name.C_Str() + "\n";
            return output;
        }
        if (const auto* embedded = scene->GetEmbeddedTexture(name.C_Str())) {
            if (!embedded->pcData) {
                throw std::runtime_error("Missing embedded image data");
            }
            if (!embedded->mHeight) {
                if (embedded->mWidth > 32 * 1024 * 1024) {
                    throw std::runtime_error("Embedded image exceeds file limit");
                }
                auto hint = std::string(embedded->achFormatHint);
                if (hint == "jpeg") {
                    hint = "jpg";
                }
                output.name = "image." + hint;
                auto* data = reinterpret_cast<const unsigned char*>(embedded->pcData);
                output.bytes.assign(data, data + embedded->mWidth);
            } else {
                auto w = embedded->mWidth, h = embedded->mHeight;
                if (!w || w > 16384 || h > 16384 || uint64_t(w) * h > (32 * 1024 * 1024 - 18) / 4) {
                    throw std::runtime_error("Embedded image exceeds dimensions/file limit");
                }
                output.name = "image.tga";
                output.bytes.resize(18 + size_t(w) * h * 4);
                auto* data = output.bytes.data();
                data[2] = 2;
                data[12] = w & 255;
                data[13] = w >> 8;
                data[14] = h & 255;
                data[15] = h >> 8;
                data[16] = 32;
                data[17] = 0x28;
                for (size_t i = 0; i < size_t(w) * h; ++i) {
                    const auto& p = embedded->pcData[i];
                    auto* dst = data + 18 + i * 4;
                    dst[0] = p.b;
                    dst[1] = p.g;
                    dst[2] = p.r;
                    dst[3] = p.a;
                }
            }
        } else {
            std::filesystem::path path;
            try {
                path = companion(source, companionName(source, name.C_Str()));
            } catch (const std::filesystem::filesystem_error&) {
                throw; // IO/permission failures are not missing-texture errors.
            } catch (const std::runtime_error& error) {
                // Unsafe authoring-machine paths are optional, never opened.
                result.warnings += std::string("Skipped texture reference: ") + name.C_Str() +
                                   ": " + error.what() + "\n";
                return output;
            }
            std::error_code ec;
            const auto status = std::filesystem::status(path, ec);
            if (status.type() == std::filesystem::file_type::not_found &&
                (!ec || ec == std::errc::no_such_file_or_directory)) {
                result.warnings += std::string("Missing optional texture; using material color: ") +
                                   name.C_Str() + "\n";
                return output;
            }
            if (ec) {
                throw std::filesystem::filesystem_error("Cannot inspect model texture", path, ec);
            }
            auto bytes = readFile(path, 32 * 1024 * 1024);
            result.dependencies.insert(path);
            output.name = path.string();
            output.bytes = std::move(bytes);
        }
        return output;
    };
    for (unsigned i = 0; i < scene->mNumMaterials; ++i) {
        const auto* material = scene->mMaterials[i];
        Material out;
        aiString name;
        material->Get(AI_MATKEY_NAME, name);
        out.name = name.C_Str();
        aiColor4D color{1, 1, 1, 1};
        if (aiGetMaterialColor(material, AI_MATKEY_BASE_COLOR, &color) != AI_SUCCESS) {
            aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &color);
        }
        out.values.color = {color.r, color.g, color.b};
        out.values.alpha = color.a;
        float opacity = 1;
        if (material->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS) {
            out.values.alpha = opacity;
        }
        out.diffuse =
            texture(material,
                    material->GetTextureCount(aiTextureType_BASE_COLOR) ? aiTextureType_BASE_COLOR
                                                                        : aiTextureType_DIFFUSE);
        out.normal =
            texture(material,
                    material->GetTextureCount(aiTextureType_NORMALS) ? aiTextureType_NORMALS
                                                                     : aiTextureType_HEIGHT);
        out.values.shader = out.values.alpha < 1 ? 2 : !out.normal.name.empty() ? 1 : 0;
        if (!validMaterial(out.values)) {
            throw std::runtime_error("Invalid imported material");
        }
        result.materials.push_back(std::move(out));
    }
    size_t vertices = 0;
    for (const auto& instance : meshNodes) {
        if (instance.first >= scene->mNumMeshes || result.meshes.size() >= 1024) {
            throw std::runtime_error("Invalid mesh instance/count");
        }
        const auto* sourceMesh = scene->mMeshes[instance.first];
        if (sourceMesh->mNumAnimMeshes) {
            throw std::runtime_error("Morph targets are unsupported");
        }
        if (sourceMesh->mNumVertices > maxModelVertices - vertices ||
            sourceMesh->mNumFaces > maxModelVertices / 3 || sourceMesh->mNumBones > 4096) {
            throw std::runtime_error("Model geometry count limit exceeded");
        }
        vertices += sourceMesh->mNumVertices;
        Mesh out;
        out.name = sourceMesh->mName.C_Str();
        out.node = instance.second;
        out.material = sourceMesh->mMaterialIndex;
        if (out.material >= result.materials.size()) {
            throw std::runtime_error("Invalid mesh material");
        }
        for (unsigned i = 0; i < sourceMesh->mNumVertices; ++i) {
            out.positions.push_back(vector(sourceMesh->mVertices[i]));
            if (sourceMesh->HasNormals()) {
                out.normals.push_back(vector(sourceMesh->mNormals[i]));
            }
            out.uv.push_back(sourceMesh->HasTextureCoords(0)
                                 ? vector(sourceMesh->mTextureCoords[0][i])
                                 : Vec3{});
        }
        for (unsigned i = 0; i < sourceMesh->mNumFaces; ++i) {
            const auto& face = sourceMesh->mFaces[i];
            if (face.mNumIndices != 3) {
                continue;
            }
            out.faces.push_back({face.mIndices[0], face.mIndices[1], face.mIndices[2]});
        }
        for (unsigned i = 0; i < sourceMesh->mNumBones; ++i) {
            const auto* bone = sourceMesh->mBones[i];
            auto found = nodeIds.find(bone->mName.C_Str());
            if (found == nodeIds.end()) {
                throw std::runtime_error("Missing bone node");
            }
            Bone value;
            value.node = bone->mNode && nodePointers.count(bone->mNode)
                             ? nodePointers.at(bone->mNode)
                             : found->second;
            value.offset = matrix(bone->mOffsetMatrix);
            if (bone->mNumWeights > sourceMesh->mNumVertices) {
                throw std::runtime_error("Invalid bone weight count");
            }
            for (unsigned w = 0; w < bone->mNumWeights; ++w) {
                const auto weight = bone->mWeights[w];
                if (weight.mVertexId >= out.positions.size() || !std::isfinite(weight.mWeight) ||
                    weight.mWeight < 0) {
                    throw std::runtime_error("Invalid bone weight");
                }
                value.weights.push_back({weight.mVertexId, weight.mWeight});
            }
            out.bones.push_back(std::move(value));
        }
        if (!out.faces.empty()) {
            result.meshes.push_back(std::move(out));
        }
    }
    result.warnings +=
        "Assimp materials use the engine diffuse/alpha/normal approximation, not full PBR shading.\n";
    return result;
}
} // namespace SourceModels
