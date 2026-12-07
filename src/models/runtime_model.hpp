#pragma once
#include "models/model_asset.hpp"
#include "models/skeleton_pose.hpp"

// Renderer-owned metadata only. No JSON, vertex/weight arrays or image payloads.
// CPU geometry and skin streams are staged separately then uploaded/released.
struct RuntimeModel {
    struct Lod {
        float distance;
        std::string mesh;
    };
    bool streamed = false;
    int version = 1, node = -1;
    float scale = 1, lodSourceScale = -1;
    std::size_t vertexCount = 0;
    std::string settings;
    ModelOwnedArray<std::string> parts;
    ModelOwnedArray<Lod> lods;
    ModelOwnedArray<std::pair<int, Mat4>> bones;
    std::shared_ptr<const SkeletonPose> skeleton;
    explicit RuntimeModel(const Json& doc) {
        streamed = doc.value("streamedModel", false) || doc.value("streamedPart", false);
        version = doc.at("version").get<int>();
        scale = modelImportScale(doc);
        settings = doc.value("settings", std::string{});
        node = doc.value("node", -1);
        if (doc.contains("vertices") || doc.contains("vertexCount")) {
            vertexCount = modelVertexCount(doc);
        }
        if (version == 2) {
            const auto& entries = doc.at("parts");
            if (!entries.is_array() || entries.empty() || entries.size() > 1024) {
                throw std::runtime_error("Invalid runtime model parts");
            }
            parts.reserve(entries.size());
            for (const auto& part : entries) {
                parts.push_back(part.at("mesh").get<std::string>());
            }
        }
        if (doc.contains("bones")) {
            const auto& entries = doc.at("bones");
            if (!entries.is_array() || entries.size() > 4096) {
                throw std::runtime_error("Invalid runtime bones");
            }
            bones.reserve(entries.size());
            for (const auto& bone : entries) {
                bones.push_back({bone.at("node").get<int>(), modelMatrix(bone.at("offset"))});
            }
        }
        if (doc.contains("nodes") && doc.contains("animations") && !doc.at("nodes").empty()) {
            skeleton = makeSkeletonPose(doc);
        }
        lodSourceScale = doc.value("lodSourceScale", -1.f);
        if (doc.contains("lods") && doc.at("lods").is_array() && doc.at("lods").size() <= 8) {
            lods.reserve(doc.at("lods").size());
            for (const auto& level : doc.at("lods")) {
                lods.push_back(
                    {level.at("distance").get<float>(), level.at("mesh").get<std::string>()});
            }
        }
    }
    std::size_t storageBytes() const {
        std::size_t bytes = sizeof(*this) + settings.capacity() +
                            parts.capacity() * sizeof(std::string) + lods.capacity() * sizeof(Lod) +
                            bones.capacity() * sizeof(bones[0]);
        for (const auto& part : parts) {
            bytes += part.capacity();
        }
        for (const auto& lod : lods) {
            bytes += lod.mesh.capacity();
        }
        if (skeleton) {
            bytes += skeleton->storageBytes();
        }
        return bytes;
    }
};

inline std::map<std::string, RuntimeModel>
runtimeModelRecords(const ModelDocumentCache& documents) {
    std::map<std::string, RuntimeModel> result;
    auto decode = [&](const std::string& key, const Json& doc) {
        if (doc.value("format", std::string{}) == "LegacyEngineMesh") {
            result.emplace(key, RuntimeModel(doc));
        }
    };
    for (const auto& entry : documents) {
        decode(entry.first, (*entry.second));
        if ((*entry.second).contains("embeddedAssets") &&
            !entry.second->value("streamedModel", false)) {
            for (auto child = (*entry.second).at("embeddedAssets").begin();
                 child != (*entry.second).at("embeddedAssets").end();
                 ++child) {
                decode(entry.first + "#" + child.key(), child.value());
            }
        }
    }
    return result;
}
