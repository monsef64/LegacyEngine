#include "models/model_import.hpp"
#include "materials/material_io.hpp"
#include "models/mesh_lod.hpp"
#include "models/source_scene.hpp"
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

std::string modelImportExtensions() {
    return "obj;gltf;glb;m3d;vox";
}

bool importableModel(const std::filesystem::path& path) {
    const auto extension = AssetManager::extension(path);
    return extension == ".obj" || extension == ".gltf" || extension == ".glb" ||
           extension == ".m3d" || extension == ".vox";
}
Json decodeSourceModel(const std::filesystem::path& source, bool cookForStreaming) {
    LowMemory::ModelAllocationScope modelMemory;
    if (!importableModel(source.string())) {
        throw std::runtime_error("Supported model formats: OBJ, GLB, glTF, M3D and VOX only");
    }
    if (!std::filesystem::is_regular_file(source) ||
        std::filesystem::file_size(source) > 256 * 1024 * 1024) {
        throw std::runtime_error("Model source must be a file smaller than 256 MiB");
    }
    auto scene = SourceModels::load(source);
    Json nodes = std::move(scene.nodes), animations = std::move(scene.animations);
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
    std::string warnings = std::move(scene.warnings);
    try {
        auto texture = [&](const SourceModels::Texture& value, const std::string& label) {
            if (value.name.empty()) {
                return std::string{};
            }
            const auto before = generated.size();
            try {
                auto extension = AssetManager::extension(value.name);
                if (!materialTexturePath("image" + extension)) {
                    throw std::runtime_error("Unsupported texture format");
                }
                auto bytes = value.bytes.empty()
                                 ? SourceModels::readFile(value.name, 32 * 1024 * 1024)
                                 : value.bytes;
                const auto file = allocateChild(label + extension);
                generatedImages[file] = std::move(bytes);
                return file;
            } catch (const std::exception& error) {
                while (generated.size() > before) {
                    generatedImages.erase(generated.back());
                    subAssetNames.erase(generated.back());
                    generated.pop_back();
                }
                warnings += value.name + ": " + error.what() + "\n";
                return std::string{};
            }
        };
        for (unsigned instance = 0; instance < scene.meshes.size(); ++instance) {
            const unsigned m = instance;
            const auto* mesh = &scene.meshes[instance];
            struct Face {
                unsigned index;
                Vec3 center;
            };
            DocumentArray<Face> faces;
            faces.reserve(std::min<std::size_t>(mesh->faces.size(), maxModelVertices / 3));
            for (unsigned f = 0; f < mesh->faces.size(); ++f) {
                const auto& face = mesh->faces[f];
                if (face.size() != 3) {
                    continue;
                }
                Vec3 center{};
                for (unsigned i = 0; i < 3; ++i) {
                    if (face[i] >= mesh->positions.size()) {
                        throw std::runtime_error("Invalid mesh index");
                    }
                    const auto& v = mesh->positions[face[i]];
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
            const bool split = mesh->bones.size() == 0 && animations.size() == 0;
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
                if (mesh->bones.size() > 4096) {
                    throw std::runtime_error("Too many mesh bones");
                }
                if (mesh->bones.size()) {
                    vertexWeights.resize(mesh->positions.size());
                }
                std::size_t triangleVertices = 0;
                for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                    if (mesh->faces[faces[f].index].size() == 3) {
                        if (triangleVertices > maxModelVertices - 3) {
                            throw std::runtime_error("Model vertex limit exceeded");
                        }
                        triangleVertices += 3;
                    }
                }
                if (triangleVertices > maxModelVertices - count) {
                    throw std::runtime_error("Model vertex limit exceeded");
                }
                if (!mesh->bones.size()) {
                    if (mesh->positions.size() > maxModelVertices) {
                        throw std::runtime_error("Source vertex limit exceeded");
                    }
                    remap.resize(mesh->positions.size(), UINT32_MAX);
                    indices.reserve(triangleVertices * 4);
                }
                vertices.reserve(
                    (mesh->bones.size()
                         ? triangleVertices
                         : std::min<std::size_t>(triangleVertices, mesh->positions.size())) *
                    32);
                if (mesh->bones.size()) {
                    packedWeights.resize((triangleVertices + 1) * 4);
                }
                for (unsigned b = 0; b < mesh->bones.size(); ++b) {
                    const auto& bone = mesh->bones[b];
                    if (bone.node < 0 || std::size_t(bone.node) >= nodes.size()) {
                        throw std::runtime_error("Missing bone node");
                    }
                    bones.push_back({{"node", bone.node}, {"offset", bone.offset}});
                    for (const auto& value : bone.weights) {
                        if (value.first >= mesh->positions.size() || !std::isfinite(value.second) ||
                            value.second < 0) {
                            throw std::runtime_error("Invalid bone weight");
                        }
                        if (vertexWeights[value.first].size() >= 4096) {
                            throw std::runtime_error("Too many vertex influences");
                        }
                        vertexWeights[value.first].push_back({b, value.second});
                    }
                }

                // Reserve the final CSR payload once. Do not grow or concatenate a
                // second full expanded influence buffer during packing.
                if (mesh->bones.size()) {
                    std::size_t pairs = 0;
                    for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                        const auto& face = mesh->faces[faces[f].index];
                        if (face.size() != 3) {
                            continue;
                        }
                        for (unsigned i = 0; i < 3; ++i) {
                            if (face[i] >= mesh->positions.size()) {
                                throw std::runtime_error("Invalid mesh index");
                            }
                            const auto n = vertexWeights[face[i]].size();
                            if (n > 16 * 1024 * 1024 - pairs) {
                                throw std::runtime_error("Skin influences exceed 128 MiB");
                            }
                            pairs += n;
                        }
                    }
                    packedWeights.reserve(packedWeights.size() + pairs * 8);
                }
                for (std::size_t f = chunkBegin; f < chunkEnd; ++f) {
                    const auto& face = mesh->faces[faces[f].index];
                    if (face.size() != 3) {
                        continue;
                    }
                    if ((count += 3) > maxModelVertices) {
                        throw std::runtime_error("Model exceeds 500,000 triangles");
                    }
                    for (unsigned i = 0; i < 3; ++i) {
                        const auto index = face[i];
                        if (index >= mesh->positions.size()) {
                            throw std::runtime_error("Invalid mesh index");
                        }
                        const auto& p = mesh->positions[index];
                        const auto n =
                            !mesh->normals.empty() ? mesh->normals[index] : Vec3{0, 1, 0};
                        const auto uv = !mesh->uv.empty() ? mesh->uv[index] : Vec3{};
                        if (!validModelVertex({{p.x, p.y, p.z}, {n.x, n.y, n.z}, uv.x, uv.y})) {
                            throw std::runtime_error("Invalid model vertex");
                        }
                        if (mesh->bones.size() || remap[index] == UINT32_MAX) {
                            if (!mesh->bones.size()) {
                                remap[index] = std::uint32_t(vertices.size() / 32);
                            }
                            ModelBuffers::appendVertex(
                                vertices, {{p.x, p.y, p.z}, {n.x, n.y, n.z}, uv.x, uv.y});
                        }
                        if (!mesh->bones.size()) {
                            ModelBuffers::append(indices, remap[index]);
                        }
                        if (mesh->bones.size()) {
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
                if (!mesh->name.empty()) {
                    subAssetNames[meshPath] = mesh->name.c_str();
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
                if (mesh->bones.size()) {
                    ModelBuffers::setUint32(packedWeights, triangleVertices * 4, influenceCount);
                    packedMesh["weightEncoding"] = "csr-u32-f32le";
                    packedMesh["weights"] = Json::binary(std::move(packedWeights));
                } else {
                    packedMesh["rigidWeights"] = true;
                    packedMesh["weights"] = Json::array();
                }
                packedMesh["bones"] = std::move(bones);
                packedMesh["node"] = mesh->node;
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
                auto found = materials.find(mesh->material);
                if (found == materials.end()) {
                    MaterialProperties material;
                    const auto& sourceMaterial = scene.materials.at(mesh->material);
                    material = sourceMaterial.values;
                    const auto label = "Material_" + std::to_string(mesh->material);
                    material.texture = texture(sourceMaterial.diffuse, label + "_diffuse");
                    material.normalMap = texture(sourceMaterial.normal, label + "_normal");
                    const auto materialPath = allocateChild(label + ".mat");
                    if (!sourceMaterial.name.empty()) {
                        subAssetNames[materialPath] = sourceMaterial.name;
                    }
                    generatedDocuments[materialPath] = materialJson(material);
                    found = materials.emplace(mesh->material, materialPath).first;
                }
                parts.push_back({{"name",
                                  !mesh->name.empty() ? mesh->name.c_str()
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
                std::string mipWarning;
                auto mips = cookForStreaming ? generateTextureMips(image, &mipWarning)
                                             : DocumentArray<Json>{};
                if (!mipWarning.empty()) {
                    warnings += file + ": " + mipWarning + "\n";
                }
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
    LowMemory::ModelAllocationScope modelMemory;
    if (!importableModel(source) || !std::filesystem::is_regular_file(source) ||
        std::filesystem::file_size(source) > 256ull * 1024 * 1024) {
        throw std::runtime_error("Expected a source model smaller than 256 MiB");
    }
    auto scene = SourceModels::load(source);
    auto dependencies = std::move(scene.dependencies);
    return dependencies;
}
std::string importModel(AssetManager& assets,
                        const std::filesystem::path& source,
                        const std::string& folder,
                        bool publishRevision) {
    LowMemory::ModelAllocationScope modelMemory;
    if (!importableModel(source)) {
        throw std::runtime_error("Expected OBJ, GLB, glTF, M3D or VOX");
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
    LowMemory::ModelAllocationScope modelMemory;
    const auto extension = AssetManager::extension(destination);
    if (extension != ".mesh" && extension != ".lemesh" && extension != ".model") {
        throw std::runtime_error("Converted model destination must be .mesh, .lemesh or .model");
    }
    const auto output = std::filesystem::absolute(destination).lexically_normal();
    if (std::filesystem::exists(output)) {
        throw std::runtime_error("Converted model destination already exists");
    }
    if (!importableModel(source)) {
        throw std::runtime_error("Offline conversion expects OBJ, GLB, glTF, M3D or VOX");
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
    // Prepare diagnostic strings before publishing. A diagnostic allocation
    // failure must not report a failed conversion after the output exists.
    const auto conversionWarnings = document.value("warnings", std::string{});
    const auto sourceLabel = source.filename().string();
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
    if (!conversionWarnings.empty()) {
        // The editor captures converter stderr on success as well as failure;
        // retain the same warnings in the cooked container for later inspection.
        std::fprintf(stderr,
                     "Model conversion warnings for '%s':\n%s",
                     sourceLabel.c_str(),
                     conversionWarnings.c_str());
        std::fflush(stderr);
    }
}
