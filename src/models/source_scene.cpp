#include "models/source_scene.hpp"
#include <fstream>
namespace SourceModels {
DocumentBytes readFile(const std::filesystem::path& path, std::size_t limit) {
    if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("Expected regular model file: " + path.string());
    }
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    auto end = in.tellg();
    if (!in || end < 0 || std::uint64_t(end) > limit) {
        throw std::runtime_error("Model file exceeds size limit: " + path.string());
    }
    DocumentBytes bytes(static_cast<std::size_t>(end));
    in.seekg(0);
    if (!bytes.empty()) {
        in.read(reinterpret_cast<char*>(bytes.data()), bytes.size());
    }
    if (!in || in.peek() != std::char_traits<char>::eof()) {
        throw std::runtime_error("Model file changed while reading");
    }
    return bytes;
}
std::filesystem::path companion(const std::filesystem::path& source, const std::string& uri) {
    std::string name = uri;
    std::replace(name.begin(), name.end(), '\\', '/');
    if (name.empty() || name.find('\0') != std::string::npos ||
        name.find(':') != std::string::npos) {
        throw std::runtime_error("Invalid model companion URI");
    }
    auto relative = std::filesystem::u8path(name);
    if (relative.is_absolute()) {
        throw std::runtime_error("Model companion must be relative");
    }
    auto base = std::filesystem::weakly_canonical(source.parent_path());
    auto joined = base / relative;
    // Check each path prefix, not just the final file, before resolving links.
    auto prefix = base;
    for (const auto& part : relative) {
        prefix /= part;
        if (std::filesystem::is_symlink(prefix)) {
            throw std::runtime_error("Model companion may not traverse symlinks");
        }
    }
    auto result = std::filesystem::weakly_canonical(joined);
    auto tail = result.lexically_relative(base);
    if (tail.empty() || *tail.begin() == "..") {
        throw std::runtime_error("Keep model companions inside its source directory");
    }
    return result;
}
Json identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}
Json node(const std::string& name, int parent) {
    return {{"name", name},
            {"parent", parent},
            {"matrix", identity()},
            {"position", {0, 0, 0}},
            {"rotation", {0, 0, 0, 1}},
            {"scale", {1, 1, 1}}};
}
void finishMesh(Mesh& m) {
    if (m.positions.size() > maxModelVertices || m.faces.size() > maxModelVertices / 3) {
        throw std::runtime_error("Source mesh exceeds vertex/triangle limit");
    }
    if (m.uv.empty()) {
        m.uv.resize(m.positions.size());
    }
    if (m.uv.size() != m.positions.size()) {
        throw std::runtime_error("Invalid model UV count");
    }
    bool generate = m.normals.empty();
    if (generate) {
        m.normals.resize(m.positions.size());
    }
    if (m.normals.size() != m.positions.size()) {
        throw std::runtime_error("Invalid model normal count");
    }
    for (const auto& f : m.faces) {
        for (auto i : f) {
            if (i >= m.positions.size()) {
                throw std::runtime_error("Invalid model index");
            }
        }
        if (generate) {
            auto n =
                cross(m.positions[f[1]] - m.positions[f[0]], m.positions[f[2]] - m.positions[f[0]]);
            for (auto i : f) {
                m.normals[i] = m.normals[i] + n;
            }
        }
    }
    if (generate) {
        for (auto& n : m.normals) {
            auto d = dot(n, n);
            n = d > 1e-20f ? n * (1 / std::sqrt(d)) : Vec3{0, 1, 0};
        }
    }
    for (std::size_t i = 0; i < m.positions.size(); ++i) {
        if (!validModelVertex({m.positions[i], m.normals[i], m.uv[i].x, m.uv[i].y})) {
            throw std::runtime_error("Invalid model vertex");
        }
    }
}
Scene load(const std::filesystem::path& file) {
    if (!importableModel(file)) {
        throw std::runtime_error("Supported models: OBJ, glTF/GLB, M3D, VOX");
    }
    auto ext = AssetManager::extension(file);
    auto result = ext == ".obj"                     ? loadObj(file)
                  : ext == ".gltf" || ext == ".glb" ? loadGltf(file)
                  : ext == ".m3d"                   ? loadM3d(file)
                                                    : loadVox(file);
    result.dependencies.insert(std::filesystem::weakly_canonical(file));
    auto settings = std::filesystem::path(file.string() + ".import.json");
    if (std::filesystem::is_regular_file(settings)) {
        result.dependencies.insert(settings);
    }
    if (result.nodes.size() > 4096 || result.meshes.size() > 1024 ||
        result.materials.size() > 4096 || result.animations.size() > 256) {
        throw std::runtime_error("Model scene count limit exceeded");
    }
    if (result.meshes.empty()) {
        throw std::runtime_error("Model contains no triangle geometry");
    }
    // File node arrays (especially glTF) need not be parent-before-child.
    // Remap every reference into the ordering required by the runtime skeleton.
    DocumentArray<int> ids(result.nodes.size(), -1);
    Json ordered = Json::array();
    while (ordered.size() < result.nodes.size()) {
        const auto before = ordered.size();
        for (std::size_t i = 0; i < result.nodes.size(); ++i) {
            if (ids[i] >= 0) {
                continue;
            }
            int parent = result.nodes[i].at("parent");
            if (parent < -1 || parent >= int(ids.size())) {
                throw std::runtime_error("Invalid source node parent");
            }
            if (parent >= 0 && ids[parent] < 0) {
                continue;
            }
            auto value = result.nodes[i];
            value["parent"] = parent < 0 ? -1 : ids[parent];
            ids[i] = int(ordered.size());
            ordered.push_back(std::move(value));
        }
        if (before == ordered.size()) {
            throw std::runtime_error("Cyclic source node hierarchy");
        }
    }
    auto remap = [&](int id) {
        if (id < 0 || std::size_t(id) >= ids.size()) {
            throw std::runtime_error("Invalid source node reference");
        }
        return ids[id];
    };
    for (auto& mesh : result.meshes) {
        mesh.node = remap(mesh.node);
        for (auto& bone : mesh.bones) {
            bone.node = remap(bone.node);
        }
    }
    for (auto& animation : result.animations) {
        for (auto& channel : animation.at("channels")) {
            channel["node"] = remap(channel.at("node").get<int>());
        }
    }
    result.nodes = std::move(ordered);
    for (auto& mesh : result.meshes) {
        finishMesh(mesh);
        if (mesh.material >= result.materials.size()) {
            throw std::runtime_error("Invalid material index");
        }
    }
    return result;
}
} // namespace SourceModels
