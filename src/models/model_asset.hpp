#pragma once
#include "assets/asset_revision.hpp"
#include "assets/assets.hpp"
#include "materials/material.hpp"
#include "models/model_buffers.hpp"
#include "models/model_pose.hpp"
#include "project/json_io.hpp"
#include "rendering/mesh.hpp"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

inline bool modelAsset(const std::string& path) {
    return materialPathValid(path) &&
           ((!embeddedAsset(path) && sourceModelAsset(path)) ||
            AssetManager::extension(path) == ".mesh" || AssetManager::extension(path) == ".model" ||
            AssetManager::extension(path) == ".lemesh");
}
constexpr std::size_t maxModelVertices = ModelBuffers::maxVertices;
inline bool validModelVertex(const Vertex& v) {
    const float values[]{
        v.position.x, v.position.y, v.position.z, v.normal.x, v.normal.y, v.normal.z, v.u, v.v};
#if defined(__SSE2__)
    // Ordered comparisons reject NaN and infinity as well as out-of-range values.
    const auto sign = _mm_set1_ps(-0.0f), limit = _mm_set1_ps(1e6f);
    const auto a = _mm_andnot_ps(sign, _mm_loadu_ps(values));
    const auto b = _mm_andnot_ps(sign, _mm_loadu_ps(values + 4));
    return _mm_movemask_ps(_mm_and_ps(_mm_cmple_ps(a, limit), _mm_cmple_ps(b, limit))) == 15;
#else
    for (float value : values) {
        if (!std::isfinite(value) || std::abs(value) > 1e6f) {
            return false;
        }
    }
    return true;
#endif
}
inline float modelImportScale(const Json& json) {
    const float value = json.value("importScale", 1.f);
    if (!std::isfinite(value) || value < .000001f || value > 1000000.f) {
        throw std::runtime_error("Import scale must be between 0.000001 and 1000000");
    }
    return value;
}
inline std::string normalizedModelReference(std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    path = std::filesystem::path(path).lexically_normal().generic_string();
#ifdef _WIN32
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) {
        return char(std::tolower(c));
    });
#endif
    return path;
}
inline bool modelSettingsReference(const Json& document, const std::string& path) {
    return document.contains("settings") && document.at("settings").is_string() &&
           normalizedModelReference(document.at("settings").get<std::string>()) ==
               normalizedModelReference(path);
}
inline void scaleModelVertices(MeshData& mesh, float scale) {
    if (scale == 1.f) {
        return;
    }
    for (auto& vertex : mesh.vertices) {
        vertex.position = vertex.position * scale;
        if (!validModelVertex(vertex)) {
            throw std::runtime_error("Invalid scaled model coordinates");
        }
    }
}
using ModelDocumentCache = std::map<std::string, std::shared_ptr<const Json>>;
inline std::shared_ptr<const Json> sharedModelDocument(const AssetManager& assets,
                                                       const std::string& path) {
    if (!modelAsset(path)) {
        throw std::runtime_error("Expected an OBJ, FBX, M3D, VOX or legacy engine model asset");
    }
    const auto container = assetContainerPath(path).generic_string();
    auto root = embeddedAsset(path)
                    ? readModelMember(assets.resolve(container), container, embeddedAssetName(path))
                    : readModelContainer(assets.resolve(container), container);
    const Json* document = root.get();
    if (document->at("format") != "LegacyEngineMesh" ||
        (document->at("version") != 1 && document->at("version") != 2)) {
        throw std::runtime_error("Invalid model asset");
    }
    // Alias the immutable member; never clone the complete vertex/weight DOM.
    return std::shared_ptr<const Json>(std::move(root), document);
}
// Metadata queries must never hydrate a streamed member's geometry.
inline std::shared_ptr<const Json> modelMetadata(const AssetManager& assets,
                                                 const std::string& path) {
    if (!modelAsset(path)) {
        throw std::runtime_error("Expected model asset");
    }
    const auto container = assetContainerPath(path).generic_string();
    auto root = readModelContainer(assets.resolve(container), container);
    const Json* doc = root.get();
    if (embeddedAsset(path)) {
        doc = &root->at("embeddedAssets").at(embeddedAssetName(path));
    }
    return std::shared_ptr<const Json>(std::move(root), doc);
}
inline std::size_t modelVertexCount(const Json& doc) {
    if (!doc.contains("streamedMember")) {
        return ModelBuffers::Vertices(doc).size();
    }
    const auto count = doc.at("vertexCount").get<std::size_t>();
    if (!count || count % 3 || count > maxModelVertices) {
        throw std::runtime_error("Invalid model vertex count");
    }
    return count;
}
// Bounds in the manifest are in bind-node space, before import scale.
// Return false for legacy/animated assets, whose bounds still require decoding.
inline bool modelMetadataBounds(const AssetManager& assets,
                                const std::string& path,
                                Vec3& low,
                                Vec3& high,
                                unsigned depth = 0) {
    if (depth > 2) {
        throw std::runtime_error("Cyclic model bounds reference");
    }
    const auto owner = modelMetadata(assets, path);
    const auto& doc = *owner;
    if (doc.at("version") == 2) {
        if (!doc.value("streamedModel", false)) {
            return false;
        }
        const auto& parts = doc.at("parts");
        if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
            throw std::runtime_error("Invalid model parts");
        }
        const float scale = modelImportScale(doc);
        Vec3 allLow{}, allHigh{};
        bool first = true;
        for (const auto& part : parts) {
            const auto meshPath = part.at("mesh").get<std::string>();
            Vec3 a{}, b{};
            if (!modelMetadataBounds(assets, meshPath, a, b, depth + 1)) {
                return false;
            }
            // Source bundles store the root path in each part's settings; their
            // bounds already include the root scale. Older .model containers
            // often point at independent .mesh files without that back-reference,
            // so the container scale must be applied here instead.
            const auto child = modelMetadata(assets, meshPath);
            if (scale != 1.f && !modelSettingsReference(*child, path)) {
                a = a * scale;
                b = b * scale;
                for (unsigned axis = 0; axis < 3; ++axis) {
                    const float lo = axis == 0 ? a.x : axis == 1 ? a.y : a.z;
                    const float hi = axis == 0 ? b.x : axis == 1 ? b.y : b.z;
                    if (!std::isfinite(lo) || !std::isfinite(hi) || lo > hi ||
                        std::abs(lo) > 1e6f || std::abs(hi) > 1e6f) {
                        throw std::runtime_error("Invalid scaled model bounds");
                    }
                }
            }
            if (first) {
                allLow = a;
                allHigh = b;
                first = false;
            } else {
                allLow = {
                    std::min(allLow.x, a.x), std::min(allLow.y, a.y), std::min(allLow.z, a.z)};
                allHigh = {
                    std::max(allHigh.x, b.x), std::max(allHigh.y, b.y), std::max(allHigh.z, b.z)};
            }
        }
        low = allLow;
        high = allHigh;
        return true;
    }
    if (!doc.contains("streamedMember") || !doc.contains("boundsMin") ||
        !doc.contains("boundsMax")) {
        return false;
    }
    float scale = modelImportScale(doc);
    if (doc.contains("settings")) {
        scale *= modelImportScale(*modelMetadata(assets, doc.at("settings").get<std::string>()));
    }
    const auto& a = doc.at("boundsMin");
    const auto& b = doc.at("boundsMax");
    if (!a.is_array() || !b.is_array() || a.size() != 3 || b.size() != 3) {
        throw std::runtime_error("Invalid model bounds");
    }
    for (unsigned i = 0; i < 3; ++i) {
        const auto lo = a.at(i).get<float>() * scale, hi = b.at(i).get<float>() * scale;
        if (!std::isfinite(lo) || !std::isfinite(hi) || lo > hi || std::abs(lo) > 1e6f ||
            std::abs(hi) > 1e6f) {
            throw std::runtime_error("Invalid scaled model bounds");
        }
    }
    low = {a[0].get<float>() * scale, a[1].get<float>() * scale, a[2].get<float>() * scale};
    high = {b[0].get<float>() * scale, b[1].get<float>() * scale, b[2].get<float>() * scale};
    return true;
}
// Explicit owning copy for tools which edit and serialize the document.
inline Json modelDocument(const AssetManager& assets, const std::string& path) {
    return *sharedModelDocument(assets, path);
}
inline const Json& cachedModelDocument(const AssetManager& assets,
                                       const std::string& path,
                                       ModelDocumentCache* cache) {
    if (embeddedAsset(path)) {
        const auto& root =
            cachedModelDocument(assets, assetContainerPath(path).generic_string(), cache);
        if (!root.value("streamedModel", false)) {
            const auto& child = root.at("embeddedAssets").at(embeddedAssetName(path));
            if (child.at("format") != "LegacyEngineMesh" || child.at("version") != 1) {
                throw std::runtime_error("Invalid embedded mesh");
            }
            return child;
        }
    }
    auto it = cache->find(path);
    if (it == cache->end()) {
        it = cache->emplace(path, sharedModelDocument(assets, path)).first;
    }
    return *it->second;
}
inline MeshData loadModelAsset(const AssetManager& assets,
                               const std::string& path,
                               unsigned depth = 0,
                               int animation = -1,
                               float time = 0,
                               ModelDocumentCache* cache = nullptr) {
    LowMemory::ModelAllocationScope modelMemory;
    if (depth > 2) {
        throw std::runtime_error("Cyclic model reference");
    }
    ModelDocumentCache localCache;
    if (!cache) {
        cache = &localCache;
    }
    const auto& json = cachedModelDocument(assets, path, cache);
    MeshData mesh;
    if (json.at("version") == 2) {
        const auto& parts = json.at("parts");
        if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
            throw std::runtime_error("Invalid model parts");
        }
        const float scale = modelImportScale(json);
        for (const auto& part : parts) {
            const auto partPath = part.at("mesh").get<std::string>();
            const auto& child = cachedModelDocument(assets, partPath, cache);
            auto data = loadModelAsset(assets, partPath, depth + 1, animation, time, cache);
            // Source-model/converted bundles keep their import settings in each
            // part's settings reference. Standalone legacy model containers may
            // instead own the scale only on the version-2 root; apply it once
            // unless the child already inherited that same root setting.
            if (!modelSettingsReference(child, path)) {
                scaleModelVertices(data, scale);
            }
            if (mesh.vertices.size() + data.vertices.size() > maxModelVertices) {
                throw std::runtime_error("Model vertex limit exceeded");
            }
            mesh.vertices.insert(mesh.vertices.end(), data.vertices.begin(), data.vertices.end());
        }
        return mesh;
    }
    float scale = modelImportScale(json);
    if (json.contains("settings")) {
        scale *= modelImportScale(
            cachedModelDocument(assets, json.at("settings").get<std::string>(), cache));
    }
    const ModelBuffers::Vertices vertices(json);
    mesh.vertices.reserve(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        auto vertex = vertices.at(i);
        vertex.position = vertex.position * scale;
        if (!validModelVertex(vertex)) {
            throw std::runtime_error("Invalid scaled model coordinates");
        }
        mesh.vertices.push_back(vertex);
    }
    if (json.contains("settings")) {
        const auto& root =
            cachedModelDocument(assets, json.at("settings").get<std::string>(), cache);
        // Skin in source space, then apply the common import scale once.
        for (auto& v : mesh.vertices) {
            v.position = v.position * (1 / scale);
        }
        poseModelMesh(mesh, json, root, animation, time);
        for (auto& v : mesh.vertices) {
            v.position = v.position * scale;
            if (!validModelVertex(v)) {
                throw std::runtime_error("Invalid posed geometry");
            }
        }
    }
    return mesh;
}
inline void saveModelImportScale(const AssetManager& assets, const std::string& path, float scale) {
    auto json = modelDocument(assets, path);
    const float oldScale = modelImportScale(json);
    json["importScale"] = scale;
    modelImportScale(json);
    const auto mesh = loadModelAsset(assets, path);
    for (auto vertex : mesh.vertices) {
        vertex.position = vertex.position * (scale / oldScale);
        if (!validModelVertex(vertex)) {
            throw std::runtime_error("Import scale would exceed valid geometry bounds");
        }
    }
    if (sourceModelAsset(path) || json.value("streamedModel", false)) {
        const auto owner = assetContainerPath(path).generic_string();
        writeJsonFile(
            assets.resolve(owner + ".import.json"),
            Json{{"format", "LegacyModelImport"}, {"version", 1}, {"importScale", scale}});
    } else {
        writeJsonFile(assets.resolve(path), json);
    }
    ++modelAssetRevision;
}
