#pragma once
#include "assets/assets.hpp"
#include "materials/material.hpp"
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
constexpr std::size_t maxModelVertices = 1500000;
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
inline unsigned modelAssetRevision = 0;
inline float modelImportScale(const Json& json) {
    const float value = json.value("importScale", 1.f);
    if (!std::isfinite(value) || value < .000001f || value > 1000000.f) {
        throw std::runtime_error("Import scale must be between 0.000001 and 1000000");
    }
    return value;
}
using ModelDocumentCache = std::map<std::string, std::shared_ptr<const Json>>;
inline std::shared_ptr<const Json> sharedModelDocument(const AssetManager& assets,
                                                       const std::string& path) {
    if (!modelAsset(path)) {
        throw std::runtime_error("Expected an OBJ, GLB, glTF, FBX or legacy engine model asset");
    }
    const auto container = assetContainerPath(path).generic_string();
    auto root = readModelContainer(assets.resolve(container), container);
    const Json* document = root.get();
    if (embeddedAsset(path)) {
        document = &root->at("embeddedAssets").at(embeddedAssetName(path));
    }
    if (document->at("format") != "LegacyEngineMesh" ||
        (document->at("version") != 1 && document->at("version") != 2)) {
        throw std::runtime_error("Invalid model asset");
    }
    // Alias the immutable member; never clone the complete vertex/weight DOM.
    return std::shared_ptr<const Json>(std::move(root), document);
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
        const auto& child = root.at("embeddedAssets").at(embeddedAssetName(path));
        if (child.at("format") != "LegacyEngineMesh" || child.at("version") != 1) {
            throw std::runtime_error("Invalid embedded mesh");
        }
        return child;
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
        for (const auto& part : parts) {
            auto data = loadModelAsset(
                assets, part.at("mesh").get<std::string>(), depth + 1, animation, time, cache);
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
    const auto& vertices = json.at("vertices");
    if (!vertices.is_array() || vertices.empty() || vertices.size() > maxModelVertices ||
        vertices.size() % 3) {
        throw std::runtime_error("Invalid model vertices");
    }
    mesh.vertices.reserve(vertices.size());
    for (const auto& v : vertices) {
        if (!v.is_array() || v.size() != 8) {
            throw std::runtime_error("Invalid model vertex");
        }
        Vertex vertex{
            {v[0].get<float>() * scale, v[1].get<float>() * scale, v[2].get<float>() * scale},
            {v[3].get<float>(), v[4].get<float>(), v[5].get<float>()},
            v[6].get<float>(),
            v[7].get<float>()};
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
    if (sourceModelAsset(path)) {
        const auto owner = assetContainerPath(path).generic_string();
        writeJsonFile(
            assets.resolve(owner + ".import.json"),
            Json{{"format", "LegacyModelImport"}, {"version", 1}, {"importScale", scale}});
    } else {
        writeJsonFile(assets.resolve(path), json);
    }
    ++modelAssetRevision;
}
