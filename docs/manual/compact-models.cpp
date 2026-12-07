// Display-free manual walkthrough against actual source-model fixtures.
#include "animation/animation_clip.hpp"
#include "models/runtime_model.hpp"
#include "rendering/gpu_skinning.hpp"
#include <iostream>
int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const auto file = std::filesystem::absolute(argv[i]);
        AssetManager assets;
        assets.root = file.parent_path().parent_path();
        const auto path = file.lexically_relative(assets.root).generic_string();
        ModelDocumentCache documents;
        const auto mesh = loadModelAsset(assets, path, 0, -1, 0, &documents);
        auto records = runtimeModelRecords(documents);
        auto lodDoc = *documents.at(path);
        lodDoc["lodSourceScale"] = 2.f;
        lodDoc["importScale"] = 2.f;
        lodDoc["lods"] = Json::array({Json{{"distance", 25.f}, {"mesh", "Models/lower.mesh"}}});
        const RuntimeModel lodRecord(lodDoc);
        if (lodRecord.scale != 2.f || lodRecord.lodSourceScale != 2.f ||
            lodRecord.lods.size() != 1 || lodRecord.lods[0].distance != 25.f ||
            lodRecord.lods[0].mesh != "Models/lower.mesh") {
            return 1;
        }

        const auto& root = records.at(path);
        std::size_t vertices = 0, metadata = 0, serialized = 0;
        for (const auto& entry : documents) {
            serialized += entry.second->dump().size();
        }
        for (const auto& entry : records) {
            metadata += entry.second.storageBytes();
        }
        for (const auto& part : root.parts) {
            const auto& typed = records.at(part);
            const auto& original = cachedModelDocument(assets, part, &documents);
            if (typed.vertexCount != ModelBuffers::Vertices(original).size() ||
                typed.scale != modelImportScale(original)) {
                return 1;
            }
            vertices += typed.vertexCount;
            if (original.contains("weights")) {
                const auto source = GpuSkinning::prepareSource(original);
                if (source.data.size() != typed.vertexCount ||
                    source.ranges.size() != 2 * typed.vertexCount) {
                    return 1;
                }
                if (typed.bones.size() != original.at("bones").size()) {
                    return 1;
                }
            }
        }
        if (root.version == 2 && vertices != mesh.vertices.size()) {
            return 1;
        }
        const auto& document = *documents.at(path);
        if (root.skeleton) {
            for (int clip = -1; clip < int(document.at("animations").size()); ++clip) {
                for (float time : {0.f, .2f, .5f}) {
                    Animation a;
                    a.modelAnimation = clip;
                    a.time = time;
                    const auto typed = root.skeleton->evaluate(a);
                    const auto old = modelGlobalPose(document, clip, time);
                    if (typed.size() != old.size()) {
                        return 1;
                    }
                    for (std::size_t node = 0; node < typed.size(); ++node) {
                        for (int lane = 0; lane < 16; ++lane) {
                            if (std::abs(typed[node].m[lane] - old[node].m[lane]) >
                                .001f + 1e-5f * std::abs(old[node].m[lane])) {
                                return 1;
                            }
                        }
                    }
                }
            }
        }
        if (root.skeleton && !document.at("animations").empty()) {
            Animation fade;
            fade.modelAnimation = 0;
            fade.time = .5f;
            fade.blendSourceAnimation = 0;
            fade.blendSourceTime = .2f;
            fade.blendWeight = .35f;
            for (bool frozen : {false, true}) {
                if (frozen) {
                    fade.blendFrozenPose = root.skeleton->local(0, .1f);
                }
                const auto typed = root.skeleton->evaluate(fade);
                const auto old = modelGlobalPose(document,
                                                 fade.modelAnimation,
                                                 fade.time,
                                                 fade.blendSourceAnimation,
                                                 fade.blendSourceTime,
                                                 fade.blendWeight,
                                                 frozen ? &fade.blendFrozenPose : nullptr);
                for (std::size_t node = 0; node < typed.size(); ++node) {
                    for (int lane = 0; lane < 16; ++lane) {
                        if (std::abs(typed[node].m[lane] - old[node].m[lane]) >
                            .001f + 1e-5f * std::abs(old[node].m[lane])) {
                            return 1;
                        }
                    }
                }
            }
        }
        // Drop the staging DOM, including the optional global cache; typed data
        // remains usable with neither vertices/weights nor image hex in JSON.
        documents.clear();
        lodDoc = Json{};
        releaseModelContainerCache();
        if (root.skeleton) {
            Animation bind;
            if (root.skeleton->evaluate(bind).empty()) {
                return 1;
            }
        }
        if (metadata >= serialized && serialized > 10000) {
            return 1;
        }
        std::cout << "COMPACT_MODEL_OK " << file.filename() << " vertices=" << mesh.vertices.size()
                  << " records=" << records.size() << " metadata_bytes=" << metadata
                  << " original_serialized_json_bytes=" << serialized << '\n';
    }
}
