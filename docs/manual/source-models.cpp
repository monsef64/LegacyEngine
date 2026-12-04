// Manual source-model loading walkthrough, not a test target.
#include "animation/animation_clip.hpp"
#include "animation/bone_attachment_system.hpp"
#include "materials/material_io.hpp"
#include "models/model_import.hpp"
#include "project/export_dependencies.hpp"
#include <iostream>
int main(int argc, char** argv) {
    const auto base = std::filesystem::path(
        ".cache/source-model-walkthrough-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(base / "Original");
    std::ofstream(base / "Original/triangle.obj")
        << "mtllib triangle.mtl\no Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl Test\nf 1 2 3\n";
    std::ofstream(base / "Original/triangle.mtl") << "newmtl Test\nKd 0.3 0.6 0.9\n";
    AssetManager assets;
    assets.root = base / "Assets";
    std::filesystem::create_directories(assets.root / "Models");
    auto path = importModel(assets, base / "Original/triangle.obj", "Models");
    if (path != "Models/triangle.obj" || assets.files().size() != 2) {
        return 1;
    }
    const auto original = readAssetBytes(base / "Original/triangle.obj", 1024);
    if (original != readAssetBytes(assets.resolve(path), 1024)) {
        return 1;
    }
    auto doc = modelDocument(assets, path);
    const auto member = doc.at("parts")[0].at("mesh").get<std::string>();
    const auto material = doc.at("parts")[0].at("material").get<std::string>();
    if (member.find(path + "#") != 0 || material.find(path + "#") != 0) {
        return 1;
    }
    auto mesh = loadModelAsset(assets, member);
    auto mat = loadMaterial(assets, material);
    if (mesh.vertices.size() != 3 || mat.color.y < .59f) {
        return 1;
    }
    bool readOnly = false;
    try {
        writeJsonFile(assets.resolve(material), materialJson(mat));
    } catch (const std::exception&) {
        readOnly = true;
    }
    if (!readOnly) {
        return 1;
    }
    const auto closure =
        GameExport::exportDependencies(assets, Json{{"model", member}}.dump(), "", false);
    if (!closure.count(path) || !closure.count("Models/triangle.mtl")) {
        return 1;
    }
    saveModelImportScale(assets, path, 2.f);
    const auto scaled = loadModelAsset(assets, member);
    float maximum = 0;
    for (const auto& vertex : scaled.vertices) {
        maximum = std::max(maximum, vertex.position.x);
    }
    if (maximum < 1.99f || maximum > 2.01f) {
        return 1;
    }
    if (readAssetBytes(assets.resolve(path), 1024) != original) {
        return 1;
    }
    const auto scaledClosure =
        GameExport::exportDependencies(assets, Json{{"model", member}}.dump(), "", false);
    if (!scaledClosure.count(path + ".import.json")) {
        return 1;
    }
    std::filesystem::remove(assets.resolve(path + ".import.json"));
    const auto resetMesh = loadModelAsset(assets, member);
    maximum = 0;
    for (const auto& vertex : resetMesh.vertices) {
        maximum = std::max(maximum, vertex.position.x);
    }
    if (maximum < .99f || maximum > 1.01f) {
        return 1;
    }
    std::cout
        << "SOURCE_SCALE_OK scale=2; original bytes unchanged; sidecar exported; removal restores scale=1\n";
    const auto deps = modelSourceDependencies(assets.resolve(path));
    if (deps.size() < 2) {
        return 1;
    }
    if (assets.files().size() != 2) {
        return 1;
    }
    std::cout
        << "SOURCE_OBJ_OK original bytes preserved; 3 decoded vertices; virtual material; companions="
        << deps.size() << "; no converted files; read-only guard=1\n";
    for (int i = 1; i < argc; ++i) {
        const auto fixture = std::filesystem::absolute(argv[i]);
        AssetManager fixtureAssets;
        fixtureAssets.root = fixture.parent_path().parent_path();
        const auto logical = fixture.lexically_relative(fixtureAssets.root).generic_string();
        const auto before = std::filesystem::file_size(fixture);
        const auto document = modelDocument(fixtureAssets, logical);
        const auto part = document.at("parts")[0].at("mesh").get<std::string>();
        const auto geometry = loadModelAsset(fixtureAssets, part);
        if (geometry.vertices.empty() || before != std::filesystem::file_size(fixture)) {
            return 1;
        }
        const auto materialPath = document.at("parts")[0].at("material").get<std::string>();
        const auto material = loadMaterial(fixtureAssets, materialPath);
        if (!material.texture.empty()) {
            const auto bytes =
                readAssetBytes(fixtureAssets.resolve(material.texture), 32 * 1024 * 1024);
            if (bytes.empty()) {
                return 1;
            }
            std::cout << "SOURCE_TEXTURE_OK " << material.texture << " bytes=" << bytes.size()
                      << '\n';
        }
        for (const auto& subAsset : document.at("subAssets")) {
            const auto ref = subAsset.get<std::string>();
            if (AssetManager::extension(ref) == ".leanim") {
                const auto clip = loadAnimationClip(fixtureAssets, ref);
                if (!clip.skeleton || clip.model != logical || clip.duration <= 0) {
                    return 1;
                }
                const auto& typed = BoneAttachments::skeleton(fixtureAssets, part);
                if (typed.names.size() != document.at("nodes").size()) {
                    return 1;
                }
                for (float time : {0.f, clip.duration * .5f, clip.duration}) {
                    Animation animation;
                    animation.modelAnimation = clip.modelAnimation;
                    animation.time = time;
                    const auto compact = typed.pose.evaluate(animation);
                    const auto previous = modelGlobalPose(document, clip.modelAnimation, time);
                    if (compact.size() != previous.size()) {
                        return 1;
                    }
                    for (std::size_t node = 0; node < compact.size(); ++node) {
                        for (int lane = 0; lane < 16; ++lane) {
                            if (std::abs(compact[node].m[lane] - previous[node].m[lane]) >
                                .001f + 1e-5f * std::abs(previous[node].m[lane])) {
                                std::cerr << "POSE_MISMATCH time=" << time << " node=" << node
                                          << " lane=" << lane << " typed=" << compact[node].m[lane]
                                          << " old=" << previous[node].m[lane] << "\n";
                                return 1;
                            }
                        }
                    }
                }
                std::cout << "TYPED_ATTACHMENT_OK names=" << typed.names.size()
                          << "; pose matches JSON evaluator\n";
                std::cout << "SOURCE_ANIMATION_OK " << ref << " seconds=" << clip.duration << '\n';
            }
        }
        std::cout << "SOURCE_FIXTURE_OK " << fixture.filename()
                  << " vertices=" << geometry.vertices.size()
                  << " animations=" << document.at("animations").size() << '\n';
    }
}
