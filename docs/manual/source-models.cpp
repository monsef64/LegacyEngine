// Manual source-model loading walkthrough, not a test target.
#include "models/model_import.hpp"
#include "materials/material_io.hpp"
#include "project/export_dependencies.hpp"
#include <iostream>
int main(int argc, char** argv) {
    const auto base = std::filesystem::path(".cache/source-model-walkthrough");
    std::filesystem::create_directories(base / "Original");
    std::ofstream(base / "Original/triangle.obj") << "mtllib triangle.mtl\no Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl Test\nf 1 2 3\n";
    std::ofstream(base / "Original/triangle.mtl") << "newmtl Test\nKd 0.3 0.6 0.9\n";
    AssetManager assets; assets.root = base / "Assets";
    std::filesystem::create_directories(assets.root / "Models");
    auto path = importModel(assets, base / "Original/triangle.obj", "Models");
    if (path != "Models/triangle.obj" || assets.files().size() != 2) return 1;
    const auto original = readAssetBytes(base / "Original/triangle.obj", 1024);
    if (original != readAssetBytes(assets.resolve(path), 1024)) return 1;
    auto doc = modelDocument(assets,path);
    const auto member = doc.at("parts")[0].at("mesh").get<std::string>();
    const auto material = doc.at("parts")[0].at("material").get<std::string>();
    if (member.find(path + "#") != 0 || material.find(path + "#") != 0) return 1;
    auto mesh = loadModelAsset(assets,member);
    auto mat = loadMaterial(assets,material);
    if (mesh.vertices.size()!=3 || mat.color.y < .59f) return 1;
    bool readOnly=false;
    try { writeJsonFile(assets.resolve(material),materialJson(mat)); } catch(const std::exception&) {readOnly=true;}
    if (!readOnly) return 1;
    const auto deps = modelSourceDependencies(assets.resolve(path));
    if (deps.size() < 2) return 1;
    if (assets.files().size() != 2) return 1;
    std::cout << "SOURCE_OBJ_OK original bytes preserved; 3 decoded vertices; virtual material; companions=" << deps.size() << "; no converted files; read-only guard=1\n";
    for (int i = 1; i < argc; ++i) {
        const auto fixture = std::filesystem::absolute(argv[i]);
        AssetManager fixtureAssets; fixtureAssets.root = fixture.parent_path();
        const auto before = std::filesystem::file_size(fixture);
        const auto document = modelDocument(fixtureAssets, fixture.filename().generic_string());
        const auto part = document.at("parts")[0].at("mesh").get<std::string>();
        const auto geometry = loadModelAsset(fixtureAssets, part);
        if (geometry.vertices.empty() || before != std::filesystem::file_size(fixture)) return 1;
        std::cout << "SOURCE_FIXTURE_OK " << fixture.filename() << " vertices=" << geometry.vertices.size() << " animations=" << document.at("animations").size() << '\n';
    }

}
