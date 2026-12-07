#pragma once
#include "materials/material_io.hpp"
#include "models/model_import.hpp"
#include <array>
#include <set>

// Loader-neutral staging data. No renderer pointers or third-party types escape
// a format decoder; all four formats share the existing compact cooker.
namespace SourceModels {
struct Texture {
    std::string name;
    DocumentBytes bytes;
};
struct Material {
    std::string name;
    MaterialProperties values;
    Texture diffuse, normal;
};
struct Bone {
    int node = -1;
    Json offset;
    DocumentArray<std::pair<unsigned, float>> weights;
};
struct Mesh {
    std::string name;
    unsigned material = 0;
    int node = 0;
    DocumentArray<Vec3> positions, normals, uv;
    DocumentArray<std::array<unsigned, 3>> faces;
    DocumentArray<Bone> bones;
};
struct Scene {
    Json nodes = Json::array(), animations = Json::array();
    DocumentArray<Mesh> meshes;
    DocumentArray<Material> materials;
    std::set<std::filesystem::path> dependencies;
    std::string warnings;
};
DocumentBytes readFile(const std::filesystem::path&, std::size_t limit = 256ull * 1024 * 1024);
std::filesystem::path companion(const std::filesystem::path& source, const std::string& uri);
Json identity();
Json node(const std::string& name, int parent = -1);
void finishMesh(Mesh&);
Scene load(const std::filesystem::path&);
Scene loadObj(const std::filesystem::path&);
Scene loadGltf(const std::filesystem::path&);
Scene loadM3d(const std::filesystem::path&);
Scene loadVox(const std::filesystem::path&);
} // namespace SourceModels
