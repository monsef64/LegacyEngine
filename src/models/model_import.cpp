#include "models/model_import.hpp"
#include "materials/material_io.hpp"
#include "models/mesh_lod.hpp"
#include <algorithm>
#include <assimp/DefaultIOSystem.h>
#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <map>
#include <set>
#include <sstream>

std::string modelImportExtensions() {
    return "obj;gltf;glb;fbx";
}

bool importableModel(const std::filesystem::path& path) {
    const auto extension = AssetManager::extension(path);
    return extension == ".obj" || extension == ".gltf" || extension == ".glb" ||
           extension == ".fbx";
}
Json decodeSourceModel(const std::filesystem::path& source, bool cookForStreaming) {
    if (!importableModel(source.string())) {
        throw std::runtime_error("Supported model formats: OBJ, GLB, glTF and FBX only");
    }
    if (!std::filesystem::is_regular_file(source) ||
        std::filesystem::file_size(source) > 256 * 1024 * 1024) {
        throw std::runtime_error("Model source must be a file smaller than 256 MiB");
    }
    Assimp::Importer importer;
    importer.SetPropertyBool(AI_CONFIG_PP_PTV_KEEP_HIERARCHY, true);
    const auto* scene = importer.ReadFile(
        source.string(),
        aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_ValidateDataStructure |
            aiProcess_SortByPType | aiProcess_PopulateArmatureData);
    if (!scene || !scene->HasMeshes()) {
        throw std::runtime_error(std::string("Assimp import failed for ") +
                                 source.filename().string() + ": " + importer.GetErrorString());
    }
    if (scene->mNumAnimations > 256u) {
        throw std::runtime_error("Too many model animations");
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
    Json nodes = Json::array();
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
            meshNodes.push_back({node->mMeshes[i], id});
        }
        for (unsigned i = 0; i < node->mNumChildren; ++i) {
            self(self, node->mChildren[i], id);
        }
    };
    visit(visit, scene->mRootNode, -1);
    Json animations = Json::array();
    std::size_t keyCount = 0;
    for (unsigned i = 0; i < scene->mNumAnimations; ++i) {
        const auto* a = scene->mAnimations[i];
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
            keyCount += ch->mNumPositionKeys + ch->mNumRotationKeys + ch->mNumScalingKeys;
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
        if (a->mNumMeshChannels || a->mNumMorphMeshChannels) {
            throw std::runtime_error(
                "Morph/vertex animations are not supported; skeletal animations are supported");
        }
        animations.push_back({{"name", a->mName.length ? a->mName.C_Str() : "Animation"},
                              {"duration", duration},
                              {"channels", channels}});
    }
    const auto path = source.filename().generic_string();
    const auto prefix = std::filesystem::path{};
    DocumentArray<std::string> generated;
    DocumentMap<std::string, Json> generatedDocuments;
    DocumentMap<std::string, DocumentBytes> generatedImages;
    Json subAssetNames = Json::object(), embeddedAssets = Json::object();
    DocumentArray<std::string> embeddedReferences;
    auto allocateEmbedded = [&](const std::string& leaf) {
        const auto reference = path + "#" + leaf;
        embeddedReferences.push_back(reference);
        subAssetNames[reference] = std::filesystem::path(leaf).stem().string();
        return reference;
    };
    auto allocateChild = [&](const std::string& leaf) {
        const auto name = std::filesystem::path(leaf).filename();
        const auto base = std::filesystem::path(path).stem().string() + "__" + name.stem().string();
        auto candidate = (prefix / (base + name.extension().string())).generic_string();
        generated.push_back(candidate);
        subAssetNames[candidate] = name.stem().string();
        return candidate;
    };
    Json parts = Json::array();
    DocumentMap<unsigned, std::string> materials;
    std::size_t count = 0;
    std::string warnings;
    try {
        auto texture = [&](const aiMaterial* material,
                           aiTextureType type,
                           const std::string& label) {
            aiString name;
            if (material->GetTexture(type, 0, &name) != AI_SUCCESS) {
                return std::string{};
            }
            const auto before = generated.size();
            try {
                if (const auto* embedded = scene->GetEmbeddedTexture(name.C_Str())) {
                    const std::string ext =
                        embedded->mHeight == 0 ? std::string(embedded->achFormatHint) : "tga";
                    const auto file = allocateChild(label + "." + (ext == "jpeg" ? "jpg" : ext));
                    if (!materialTexturePath(file)) {
                        throw std::runtime_error("Unsupported embedded texture format");
                    }
                    std::basic_ostringstream<char, std::char_traits<char>, JsonAllocator<char>> out(
                        std::ios::binary);
                    if (!embedded->mHeight) {
                        if (embedded->mWidth > 32 * 1024 * 1024) {
                            throw std::runtime_error("Embedded texture too large");
                        }
                        out.write(reinterpret_cast<const char*>(embedded->pcData),
                                  embedded->mWidth);
                    } else {
                        if (embedded->mWidth > 16384 || embedded->mHeight > 16384 ||
                            std::uint64_t(embedded->mWidth) * embedded->mHeight >
                                (32ull * 1024 * 1024 - 18) / 4) {
                            throw std::runtime_error("Embedded texture too large");
                        }
                        unsigned char header[18]{};
                        header[2] = 2;
                        header[12] = embedded->mWidth & 255;
                        header[13] = embedded->mWidth >> 8;
                        header[14] = embedded->mHeight & 255;
                        header[15] = embedded->mHeight >> 8;
                        header[16] = 32;
                        header[17] = 0x28;
                        out.write(reinterpret_cast<const char*>(header), 18);
                        for (unsigned i = 0; i < embedded->mWidth * embedded->mHeight; ++i) {
                            const auto& p = embedded->pcData[i];
                            const unsigned char bgra[]{p.b, p.g, p.r, p.a};
                            out.write(reinterpret_cast<const char*>(bgra), 4);
                        }
                    }
                    const auto encoded = out.str();
                    generatedImages[file] = {encoded.begin(), encoded.end()};
                    if (!out) {
                        throw std::runtime_error("Cannot copy embedded texture");
                    }
                    return file;
                }
                std::string textureName = name.C_Str();
                std::replace(textureName.begin(), textureName.end(), '\\', '/');
                const auto file = std::filesystem::path(textureName).is_absolute()
                                      ? std::filesystem::path(textureName)
                                      : source.parent_path() / textureName;
                if (!materialTexturePath(file.filename().string())) {
                    throw std::runtime_error("Unsupported texture format");
                }
                if (std::filesystem::is_symlink(file) || !std::filesystem::is_regular_file(file) ||
                    std::filesystem::file_size(file) > 256ull * 1024 * 1024) {
                    throw std::runtime_error("Invalid or oversized model texture");
                }
                const auto copied = allocateChild(label + file.extension().string());
                std::ifstream input(file, std::ios::binary);
                if (!input) {
                    throw std::runtime_error("Cannot read model texture");
                }
                // Size the actual opened stream before allocating; a path stat
                // alone cannot bound an iterator read if the file grows.
                input.seekg(0, std::ios::end);
                const auto end = input.tellg();
                if (end < 0 || std::uint64_t(end) > 32ull * 1024 * 1024) {
                    throw std::runtime_error("Packed texture exceeds 32 MiB");
                }
                input.seekg(0);
                DocumentBytes bytes(static_cast<std::size_t>(end));
                if (!bytes.empty()) {
                    input.read(reinterpret_cast<char*>(bytes.data()),
                               std::streamsize(bytes.size()));
                }
                if (!input || input.peek() != std::char_traits<char>::eof()) {
                    throw std::runtime_error("Model texture changed/truncated while reading");
                }
                generatedImages[copied] = std::move(bytes);
                return copied;
            } catch (const std::exception& error) {
                while (generated.size() > before) {
                    generatedImages.erase(generated.back());
                    subAssetNames.erase(generated.back());
                    generated.pop_back();
                }
                warnings += std::string(name.C_Str()) + ": " + error.what() + "\n";
                return std::string{};
            }
        };
        for (unsigned instance = 0; instance < meshNodes.size(); ++instance) {
            const unsigned m = meshNodes[instance].first;
            const auto* mesh = scene->mMeshes[m];
            struct Face {
                unsigned index;
                Vec3 center;
            };
            DocumentArray<Face> faces;
            faces.reserve(std::min<std::size_t>(mesh->mNumFaces, maxModelVertices / 3));
            for (unsigned f = 0; f < mesh->mNumFaces; ++f) {
                const auto& face = mesh->mFaces[f];
                if (face.mNumIndices != 3) {
                    continue;
                }
                Vec3 center{};
                for (unsigned i = 0; i < 3; ++i) {
                    if (face.mIndices[i] >= mesh->mNumVertices) {
                        throw std::runtime_error("Invalid mesh index");
                    }
                    const auto& v = mesh->mVertices[face.mIndices[i]];
                    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) ||
                        std::abs(v.x) > 1e6f || std::abs(v.y) > 1e6f || std::abs(v.z) > 1e6f) {
                        throw std::runtime_error("Invalid source coordinates");
                    }
                    center = center + Vec3{v.x, v.y, v.z} * (1.f / 3);
                }
                if (faces.size() >= maxModelVertices / 3) {
                    throw std::runtime_error("Model face limit exceeded");
                }
                faces.push_back({f, center});
            }
            const bool split = mesh->mNumBones == 0 && scene->mNumAnimations == 0;
            constexpr std::size_t chunkFaces = 8192;
            // Median partitions on the longest centroid axis keep nearby faces
            // in the same bounded chunk without changing triangle winding.
            auto partition = [&](auto&& self, std::size_t begin, std::size_t end) -> void {
                if (end - begin <= chunkFaces) {
                    return;
                }
                auto low = faces[begin].center, high = low;
                for (auto i = begin + 1; i < end; ++i) {
                    const auto p = faces[i].center;
                    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                }
                const auto extent = high - low;
                const unsigned axis = extent.x >= extent.y && extent.x >= extent.z ? 0
                                      : extent.y >= extent.z                       ? 1
                                                                                   : 2;
                const auto middle = begin + (end - begin) / 2;
                std::nth_element(faces.begin() + begin,
                                 faces.begin() + middle,
                                 faces.begin() + end,
                                 [axis](const Face& a, const Face& b) {
                                     const auto av = axis == 0   ? a.center.x
                                                     : axis == 1 ? a.center.y
                                                                 : a.center.z;
                                     const auto bv = axis == 0   ? b.center.x
                                                     : axis == 1 ? b.center.y
                                                                 : b.center.z;
                                     return av == bv ? a.index < b.index : av < bv;
                                 });
                self(self, begin, middle);
                self(self, middle, end);
            };
            if (split && !faces.empty()) {
                partition(partition, 0, faces.size());
            }
            const auto batchSize = split ? chunkFaces : std::max<std::size_t>(1, faces.size());
            for (std::size_t chunkBegin = 0; chunkBegin < faces.size(); chunkBegin += batchSize) {
                const auto chunkEnd = std::min(faces.size(), chunkBegin + batchSize);
                DocumentBytes vertices, packedWeights, indices;
                DocumentArray<std::uint32_t> remap;
                std::uint32_t influenceCount = 0;
                Json bones = Json::array();
                // Only source vertices need temporary influence lists; expanded
                // triangle weights are written directly to compact CSR buffers.
                DocumentArray<DocumentArray<std::pair<unsigned, float>>> vertexWeights;
                if (mesh->mNumBones > 4096) {
                    throw std::runtime_error("Too many mesh bones");
                }
                if (mesh->mNumBones) {
                    vertexWeights.resize(mesh->mNumVertices);
                }
                std::size_t triangleVertices = 0;
                for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                    if (mesh->mFaces[faces[f].index].mNumIndices == 3) {
                        if (triangleVertices > maxModelVertices - 3) {
                            throw std::runtime_error("Model vertex limit exceeded");
                        }
                        triangleVertices += 3;
                    }
                }
                if (triangleVertices > maxModelVertices - count) {
                    throw std::runtime_error("Model vertex limit exceeded");
                }
                if (!mesh->mNumBones) {
                    if (mesh->mNumVertices > maxModelVertices) {
                        throw std::runtime_error("Source vertex limit exceeded");
                    }
                    remap.resize(mesh->mNumVertices, UINT32_MAX);
                    indices.reserve(triangleVertices * 4);
                }
                vertices.reserve((mesh->mNumBones ? triangleVertices
                                                  : std::min<std::size_t>(triangleVertices,
                                                                          mesh->mNumVertices)) *
                                 32);
                if (mesh->mNumBones) {
                    packedWeights.resize((triangleVertices + 1) * 4);
                }
                for (unsigned b = 0; b < mesh->mNumBones; ++b) {
                    const auto* bone = mesh->mBones[b];
                    auto found = nodeIds.find(bone->mName.C_Str());
                    if (found == nodeIds.end()) {
                        throw std::runtime_error("Missing bone node");
                    }
                    const int boneNode = bone->mNode && nodePointers.count(bone->mNode)
                                             ? nodePointers.at(bone->mNode)
                                             : found->second;
                    bones.push_back({{"node", boneNode}, {"offset", matrix(bone->mOffsetMatrix)}});
                    for (unsigned w = 0; w < bone->mNumWeights; ++w) {
                        const auto value = bone->mWeights[w];
                        if (value.mVertexId >= mesh->mNumVertices ||
                            !std::isfinite(value.mWeight) || value.mWeight < 0) {
                            throw std::runtime_error("Invalid bone weight");
                        }
                        if (vertexWeights[value.mVertexId].size() >= 4096) {
                            throw std::runtime_error("Too many vertex influences");
                        }
                        vertexWeights[value.mVertexId].push_back({b, value.mWeight});
                    }
                }

                // Reserve the final CSR payload once. Do not grow or concatenate a
                // second full expanded influence buffer during packing.
                if (mesh->mNumBones) {
                    std::size_t pairs = 0;
                    for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                        const auto& face = mesh->mFaces[faces[f].index];
                        if (face.mNumIndices != 3) {
                            continue;
                        }
                        for (unsigned i = 0; i < 3; ++i) {
                            if (face.mIndices[i] >= mesh->mNumVertices) {
                                throw std::runtime_error("Invalid mesh index");
                            }
                            const auto n = vertexWeights[face.mIndices[i]].size();
                            if (n > 16 * 1024 * 1024 - pairs) {
                                throw std::runtime_error("Skin influences exceed 128 MiB");
                            }
                            pairs += n;
                        }
                    }
                    packedWeights.reserve(packedWeights.size() + pairs * 8);
                }
                for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                    const auto& face = mesh->mFaces[faces[f].index];
                    if (face.mNumIndices != 3) {
                        continue;
                    }
                    if ((count += 3) > maxModelVertices) {
                        throw std::runtime_error("Model exceeds 500,000 triangles");
                    }
                    for (unsigned i = 0; i < 3; ++i) {
                        const auto index = face.mIndices[i];
                        if (index >= mesh->mNumVertices) {
                            throw std::runtime_error("Invalid mesh index");
                        }
                        const auto& p = mesh->mVertices[index];
                        const auto n =
                            mesh->HasNormals() ? mesh->mNormals[index] : aiVector3D(0, 1, 0);
                        const auto uv = mesh->HasTextureCoords(0) ? mesh->mTextureCoords[0][index]
                                                                  : aiVector3D();
                        if (!validModelVertex({{p.x, p.y, p.z}, {n.x, n.y, n.z}, uv.x, uv.y})) {
                            throw std::runtime_error("Invalid model vertex");
                        }
                        if (mesh->mNumBones || remap[index] == UINT32_MAX) {
                            if (!mesh->mNumBones) {
                                remap[index] = std::uint32_t(vertices.size() / 32);
                            }
                            ModelBuffers::appendVertex(
                                vertices, {{p.x, p.y, p.z}, {n.x, n.y, n.z}, uv.x, uv.y});
                        }
                        if (!mesh->mNumBones) {
                            ModelBuffers::append(indices, remap[index]);
                        }
                        if (mesh->mNumBones) {
                            ModelBuffers::setUint32(
                                packedWeights, (vertices.size() / 32 - 1) * 4, influenceCount);
                            for (const auto& influence : vertexWeights[index]) {
                                ModelBuffers::append(packedWeights, influence.first);
                                ModelBuffers::appendFloat(packedWeights, influence.second);
                                ++influenceCount;
                            }
                        }
                    }
                }
                if (vertices.empty()) {
                    continue;
                }
                if (parts.size() >= 1024) {
                    throw std::runtime_error("Model exceeds 1024 mesh parts");
                }
                const auto meshPath = allocateEmbedded(
                    "Mesh_" + std::to_string(instance) +
                    (faces.size() > batchSize ? "_Chunk_" + std::to_string(chunkBegin / batchSize)
                                              : "") +
                    ".mesh");
                if (mesh->mName.length) {
                    subAssetNames[meshPath] = mesh->mName.C_Str();
                }
                // Initializer-list JSON construction can copy even moved values
                // through const list elements. Assign payloads directly to transfer
                // ownership without a second complete vertex/weight tree.
                auto& packedMesh = embeddedAssets[embeddedAssetName(meshPath)];
                packedMesh = Json::object();
                packedMesh["format"] = "LegacyEngineMesh";
                packedMesh["version"] = 1;
                packedMesh["streamedPart"] = true;
                packedMesh["settings"] = path;
                packedMesh["vertexEncoding"] = "f32le-p3n3uv2";
                packedMesh["vertices"] = Json::binary(std::move(vertices));
                if (!indices.empty()) {
                    packedMesh["indexEncoding"] = "u32le";
                    packedMesh["indices"] = Json::binary(std::move(indices));
                }
                if (mesh->mNumBones) {
                    ModelBuffers::setUint32(packedWeights, triangleVertices * 4, influenceCount);
                    packedMesh["weightEncoding"] = "csr-u32-f32le";
                    packedMesh["weights"] = Json::binary(std::move(packedWeights));
                } else {
                    packedMesh["rigidWeights"] = true;
                    packedMesh["weights"] = Json::array();
                }
                packedMesh["bones"] = std::move(bones);
                packedMesh["node"] = meshNodes[instance].second;
                if (split && cookForStreaming) {
                    auto lods = generateChunkLODs(packedMesh);
                    if (!lods.empty()) {
                        packedMesh["streamedLods"] = true;
                        packedMesh["lods"] = Json::array();
                        for (std::size_t level = 0; level < lods.size(); ++level) {
                            auto& lod = lods[level];
                            const auto distance = lod.at("lodDistance").get<float>();
                            lod.erase("lodDistance");
                            const auto lodPath = allocateEmbedded(
                                std::filesystem::path(embeddedAssetName(meshPath)).stem().string() +
                                "_LOD" + std::to_string(level + 1) + ".mesh");
                            const auto vertices = ModelBuffers::Vertices(lod).size();
                            embeddedAssets[embeddedAssetName(lodPath)] = std::move(lod);
                            packedMesh["lods"].push_back({{"mesh", lodPath},
                                                          {"distance", distance},
                                                          {"vertices", vertices}});
                        }
                    }
                }
                auto found = materials.find(mesh->mMaterialIndex);
                if (found == materials.end()) {
                    MaterialProperties material;
                    const auto* sourceMaterial = scene->mMaterials[mesh->mMaterialIndex];
                    aiColor3D color(1, 1, 1);
                    sourceMaterial->Get(AI_MATKEY_COLOR_DIFFUSE, color);
                    material.color = {std::clamp(color.r, 0.f, 100.f),
                                      std::clamp(color.g, 0.f, 100.f),
                                      std::clamp(color.b, 0.f, 100.f)};
                    const auto label = "Material_" + std::to_string(mesh->mMaterialIndex);
                    material.texture =
                        texture(sourceMaterial, aiTextureType_DIFFUSE, label + "_diffuse");
                    material.normalMap =
                        texture(sourceMaterial, aiTextureType_NORMALS, label + "_normal");
                    if (!material.normalMap.empty()) {
                        material.shader = 1;
                    }
                    const auto materialPath = allocateChild(label + ".mat");
                    aiString materialName;
                    if (sourceMaterial->Get(AI_MATKEY_NAME, materialName) == AI_SUCCESS &&
                        materialName.length) {
                        subAssetNames[materialPath] = materialName.C_Str();
                    }
                    generatedDocuments[materialPath] = materialJson(material);
                    found = materials.emplace(mesh->mMaterialIndex, materialPath).first;
                }
                parts.push_back({{"name",
                                  mesh->mName.length ? mesh->mName.C_Str()
                                                     : ("Mesh " + std::to_string(m)).c_str()},
                                 {"mesh", meshPath},
                                 {"material", found->second}});
            }
        }
        if (parts.empty()) {
            throw std::runtime_error("Model contains no triangle geometry");
        }
        std::set<std::string, std::less<std::string>, JsonAllocator<std::string>> animationMembers;
        for (unsigned i = 0; i < animations.size(); ++i) {
            // Keep source labels intact. Sanitize only the virtual filename, whose
            // separators and '#' are reserved by the embedded-reference syntax.
            auto name = animations[i]["name"].get<std::string>();
            if (name.empty()) {
                name = "Animation";
            }
            for (auto& c : name) {
                if (static_cast<unsigned char>(c) < 32 ||
                    std::string("/\\#:<>\"|?*").find(c) != std::string::npos) {
                    c = '_';
                }
            }
            if (name.size() > 180) {
                name.resize(180);
            }
            auto member = name + ".leanim";
            for (unsigned suffix = 2; !animationMembers.insert(member).second; ++suffix) {
                member = name + " (" + std::to_string(suffix) + ").leanim";
            }
            const auto animationPath = allocateEmbedded(member);
            subAssetNames[animationPath] = animations[i]["name"];
            embeddedAssets[embeddedAssetName(animationPath)] =
                Json{{"format", "LegacyEngineAnimation"},
                     {"version", 1},
                     {"duration", animations[i]["duration"]},
                     {"tracks", Json::array()},
                     {"model", path},
                     {"modelAnimation", i}};
        }
        // Publish one self-contained container; staging files never become assets.
        DocumentMap<std::string, std::string> packedPaths;
        for (const auto& file : generated) {
            const auto reference =
                allocateEmbedded(std::filesystem::path(file).filename().string());
            packedPaths[file] = reference;
            if (AssetManager::extension(file) == ".mat") {
                embeddedAssets[embeddedAssetName(reference)] = generatedDocuments.at(file);
            } else {
                const auto& image = generatedImages.at(file);
                const auto size = image.size();
                if (size > 32 * 1024 * 1024) {
                    throw std::runtime_error("Packed texture exceeds 32 MiB");
                }
                auto& packedImage = embeddedAssets[embeddedAssetName(reference)];
                packedImage = Json::object();
                packedImage["format"] = "LegacyEngineImage";
                auto mips = cookForStreaming ? generateTextureMips(generatedImages.at(file))
                                             : DocumentArray<Json>{};
                if (!mips.empty()) {
                    packedImage["mips"] = Json::array();
                    for (auto& mip : mips) {
                        const auto level = mip.at("level").get<unsigned>();
                        const auto mipPath = allocateEmbedded(embeddedAssetName(reference) +
                                                              ".mip" + std::to_string(level));
                        packedImage["mips"].push_back({{"member", mipPath},
                                                       {"level", level},
                                                       {"width", mip.at("width")},
                                                       {"height", mip.at("height")}});
                        embeddedAssets[embeddedAssetName(mipPath)] = std::move(mip);
                    }
                }
                packedImage["bytes"] = Json::binary(std::move(generatedImages.at(file)));
            }
            if (subAssetNames.contains(file)) {
                subAssetNames[reference] = subAssetNames[file];
                subAssetNames.erase(file);
            }
        }
        auto remapPacked = [&](auto&& self, Json& value) -> void {
            if (value.is_string()) {
                auto found = packedPaths.find(value.get_ref<const std::string&>());
                if (found != packedPaths.end()) {
                    value = found->second;
                }
            } else if (value.is_array() || value.is_object()) {
                for (auto& child : value) {
                    self(self, child);
                }
            }
        };
        remapPacked(remapPacked, parts);
        remapPacked(remapPacked, embeddedAssets);
        auto subAssets = DocumentArray<std::string>{};
        subAssets.insert(subAssets.end(), embeddedReferences.begin(), embeddedReferences.end());
        Json packed = Json::object();
        packed["format"] = "LegacyEngineMesh";
        packed["version"] = 2;
        packed["compactContainer"] = true;
        packed["importScale"] = 1;
        packed["subAssets"] = std::move(subAssets);
        packed["embeddedAssets"] = std::move(embeddedAssets);
        packed["subAssetNames"] = std::move(subAssetNames);
        packed["parts"] = std::move(parts);
        packed["warnings"] = std::move(warnings);
        packed["nodes"] = std::move(nodes);
        packed["animations"] = std::move(animations);
        assetDocumentBytes(packed, 256 * 1024 * 1024);
        return packed;
    } catch (...) {
        throw;
    }
}

std::set<std::filesystem::path> modelSourceDependencies(const std::filesystem::path& source) {
    if (!importableModel(source) || !std::filesystem::is_regular_file(source) ||
        std::filesystem::file_size(source) > 256ull * 1024 * 1024) {
        throw std::runtime_error("Expected a source model smaller than 256 MiB");
    }
    struct Dependencies : Assimp::DefaultIOSystem {
        mutable std::set<std::filesystem::path> files;
        Assimp::IOStream* Open(const char* path, const char* mode = "rb") override {
            auto* stream = Assimp::DefaultIOSystem::Open(path, mode);
            if (stream) {
                files.insert(std::filesystem::weakly_canonical(std::filesystem::u8path(path)));
            }
            return stream;
        }
    };
    const auto original = std::filesystem::weakly_canonical(source);
    auto* io = new Dependencies;
    Assimp::Importer reader;
    reader.SetIOHandler(io);
    const auto* scene = reader.ReadFile(original.string(), aiProcess_Triangulate);
    if (!scene) {
        throw std::runtime_error(std::string("Cannot load source model: ") +
                                 reader.GetErrorString());
    }
    auto dependencies = io->files;
    for (unsigned i = 0; i < scene->mNumMaterials; ++i) {
        for (int type = aiTextureType_DIFFUSE; type <= aiTextureType_UNKNOWN; ++type) {
            for (unsigned n = 0; n < scene->mMaterials[i]->GetTextureCount(aiTextureType(type));
                 ++n) {
                aiString name;
                if (scene->mMaterials[i]->GetTexture(aiTextureType(type), n, &name) != AI_SUCCESS ||
                    scene->GetEmbeddedTexture(name.C_Str())) {
                    continue;
                }
                std::string text = name.C_Str();
                std::replace(text.begin(), text.end(), '\\', '/');
                dependencies.insert(
                    std::filesystem::weakly_canonical(original.parent_path() / text));
            }
        }
    }
    const auto settings = std::filesystem::path(original.string() + ".import.json");
    if (std::filesystem::is_regular_file(settings)) {
        dependencies.insert(settings);
    }
    return dependencies;
}
std::string importModel(AssetManager& assets,
                        const std::filesystem::path& source,
                        const std::string& folder,
                        bool publishRevision) {
    if (!importableModel(source)) {
        throw std::runtime_error("Expected OBJ, GLB, glTF or FBX");
    }
    if (std::filesystem::is_symlink(source)) {
        throw std::runtime_error("Cannot import symbolic links");
    }
    const auto original = std::filesystem::weakly_canonical(source);
    const auto dependencies = modelSourceDependencies(original);
    // Preflight the complete companion set before copying. Never silently replace
    // an existing texture/buffer belonging to another model.
    for (const auto& file : dependencies) {
        if (file == original) {
            continue;
        }
        const auto relative = file.lexically_relative(original.parent_path());
        if (relative.empty() || *relative.begin() == ".." || std::filesystem::is_symlink(file) ||
            !std::filesystem::is_regular_file(file)) {
            throw std::runtime_error(
                "Keep model dependencies inside its source directory; use directory import to preserve the layout");
        }
        const auto target =
            assets.resolve((std::filesystem::path(folder) / relative).generic_string());
        if (std::filesystem::exists(target) && !std::filesystem::equivalent(file, target)) {
            throw std::runtime_error(
                "A model companion already exists at the destination; import the containing directory instead");
        }
    }
    DocumentArray<std::filesystem::path> created;
    try {
        const auto path = assets.import(original, folder);
        const auto target = assets.resolve(path);
        if (!std::filesystem::equivalent(original, target)) {
            created.push_back(target);
        }
        for (const auto& file : dependencies) {
            if (file == original) {
                continue;
            }
            const auto relative = file.lexically_relative(original.parent_path());
            const auto destination =
                assets.resolve((std::filesystem::path(folder) / relative).generic_string());
            if (std::filesystem::exists(destination)) {
                continue;
            }
            if (std::filesystem::file_size(file) > 256ull * 1024 * 1024) {
                throw std::runtime_error("Model companion exceeds 256 MiB");
            }
            std::filesystem::create_directories(destination.parent_path());
            std::filesystem::copy_file(file, destination);
            created.push_back(destination);
        }
        if (publishRevision) {
            ++modelAssetRevision;
        }
        return path;
    } catch (...) {
        for (const auto& file : created) {
            std::error_code ignored;
            std::filesystem::remove(file, ignored);
        }
        throw;
    }
}

void convertModelAsset(const std::filesystem::path& source,
                       const std::filesystem::path& destination) {
    const auto extension = AssetManager::extension(destination);
    if (extension != ".mesh" && extension != ".lemesh" && extension != ".model") {
        throw std::runtime_error("Converted model destination must be .mesh, .lemesh or .model");
    }
    const auto output = std::filesystem::absolute(destination).lexically_normal();
    if (std::filesystem::exists(output)) {
        throw std::runtime_error("Converted model destination already exists");
    }
    if (!importableModel(source)) {
        throw std::runtime_error("Offline conversion expects OBJ, GLB, glTF or FBX");
    }
    if (std::filesystem::is_symlink(source)) {
        throw std::runtime_error("Cannot convert a symbolic-link source model");
    }
    // Cooking is explicit: merely previewing a raw source must not generate and
    // retain unused texture mips/LODs. The output embeds its dependencies.
    auto document = decodeSourceModel(source, true);
    const auto settingsFile = std::filesystem::path(source.string() + ".import.json");
    if (std::filesystem::is_regular_file(settingsFile)) {
        const auto settings = readJsonFile(settingsFile, 4096);
        if (settings.value("format", "") != "LegacyModelImport" ||
            settings.value("version", 0) != 1) {
            throw std::runtime_error("Invalid source model import settings");
        }
        const auto scale = settings.at("importScale").get<float>();
        if (!std::isfinite(scale) || scale < .000001f || scale > 1000000.f) {
            throw std::runtime_error("Invalid source model import scale");
        }
        document["importScale"] = scale;
    }
    rebaseModelReferences(
        document, source.filename().generic_string(), output.filename().generic_string());
    std::filesystem::create_directories(output.parent_path());
    const auto staging =
        output.parent_path() /
        ("." + output.filename().string() + ".convert-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp");
    try {
        std::ofstream out(staging, std::ios::binary);
        if (!out) {
            throw std::runtime_error("Cannot create model conversion staging file");
        }
        writeAssetDocument(out, document);
        out.close();
        if (!out) {
            throw std::runtime_error("Cannot finish model conversion staging file");
        }
        // Publish without replacing a destination created by another import in
        // the meantime. Both files are on the same filesystem.
        std::filesystem::create_hard_link(staging, output);
        std::error_code ignored;
        std::filesystem::remove(staging, ignored);
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove(staging, ignored);
        throw;
    }
    releaseModelContainerCache();
}
