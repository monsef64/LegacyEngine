#include "models/source_scene.hpp"
#define TINYOBJ_LOADER_C_IMPLEMENTATION
#include "tinyobj_loader_c.h"
#include <exception>
#include <map>
#include <tuple>
namespace SourceModels {
namespace {
struct ObjInput {
    std::filesystem::path source;
    std::map<std::filesystem::path, DocumentBytes> buffers;
    std::set<std::filesystem::path> dependencies;
    std::exception_ptr error;
};
void objRead(void* user, const char* filename, int isMtl, const char*, char** buf, size_t* len) {
    auto& io = *static_cast<ObjInput*>(user);
    *buf = nullptr;
    *len = 0;
    try {
        auto path = isMtl ? companion(io.source, filename) : io.source;
        auto& bytes = io.buffers[path];
        bytes = readFile(path);
        auto size = bytes.size();
        bytes.push_back(0);
        *buf = reinterpret_cast<char*>(bytes.data());
        *len = size;
        io.dependencies.insert(std::filesystem::weakly_canonical(path));
    } catch (...) {
        io.error = std::current_exception();
    }
}
struct ObjData {
    tinyobj_attrib_t attrib{};
    tinyobj_shape_t* shapes = nullptr;
    tinyobj_material_t* materials = nullptr;
    size_t shapeCount = 0, materialCount = 0;
    ~ObjData() {
        tinyobj_attrib_free(&attrib);
        tinyobj_shapes_free(shapes, shapeCount);
        tinyobj_materials_free(materials, materialCount);
    }
};
} // namespace
Scene loadObj(const std::filesystem::path& source) {
    ObjInput io;
    io.source = source;
    ObjData data;
    int status = tinyobj_parse_obj(&data.attrib,
                                   &data.shapes,
                                   &data.shapeCount,
                                   &data.materials,
                                   &data.materialCount,
                                   source.string().c_str(),
                                   objRead,
                                   &io,
                                   TINYOBJ_FLAG_TRIANGULATE);
    if (io.error) {
        std::rethrow_exception(io.error);
    }
    if (status != TINYOBJ_SUCCESS) {
        throw std::runtime_error("tinyobj_loader_c could not decode OBJ");
    }
    const auto& a = data.attrib;
    if (a.num_vertices > maxModelVertices || a.num_face_num_verts > maxModelVertices / 3 ||
        data.materialCount > 4096 || data.shapeCount > 4096) {
        throw std::runtime_error("OBJ count limit exceeded");
    }
    Scene scene;
    scene.nodes.push_back(node(source.stem().string()));
    scene.materials.emplace_back();
    for (size_t i = 0; i < data.materialCount; ++i) {
        const auto& m = data.materials[i];
        Material material;
        material.name = m.name ? m.name : "Material";
        material.values.color = {m.diffuse[0], m.diffuse[1], m.diffuse[2]};
        material.values.alpha = std::clamp(m.dissolve, 0.f, 1.f);
        if (material.values.alpha < 1) {
            material.values.shader = 2;
        }
        auto texture = [&](const char* name) {
            Texture t;
            if (name && *name) {
                auto path = companion(source, name);
                scene.dependencies.insert(path);
                t.name = path.string();
            }
            return t;
        };
        material.diffuse = texture(m.diffuse_texname);
        material.normal = texture(m.bump_texname);
        if (!material.normal.name.empty() && material.values.shader == 0) {
            material.values.shader = 1;
        }
        scene.materials.push_back(std::move(material));
    }
    using Key = std::tuple<int, int, int>;
    struct Group {
        Mesh mesh;
        std::map<Key, unsigned> indices;
        bool missingNormal = false;
    };
    std::map<std::pair<unsigned, int>, Group> groups;
    unsigned cursor = 0, shape = 0;
    for (unsigned f = 0; f < a.num_face_num_verts; ++f) {
        if (a.face_num_verts[f] != 3 || cursor + 3 > a.num_faces) {
            throw std::runtime_error("OBJ triangulation failed");
        }
        while (shape + 1 < data.shapeCount && f >= data.shapes[shape + 1].face_offset) {
            ++shape;
        }
        int material = a.material_ids ? a.material_ids[f] : -1;
        if (material < -1 || material >= int(data.materialCount)) {
            throw std::runtime_error("Invalid OBJ material");
        }
        auto& group = groups[{shape, material}];
        group.mesh.material = unsigned(material + 1);
        group.mesh.name = data.shapeCount && data.shapes[shape].name ? data.shapes[shape].name
                                                                     : source.stem().string();
        std::array<unsigned, 3> face{};
        for (unsigned k = 0; k < 3; ++k) {
            auto idx = a.faces[cursor++];
            if (idx.v_idx < 0 || unsigned(idx.v_idx) >= a.num_vertices) {
                throw std::runtime_error("Invalid OBJ position index");
            }
            if (idx.vn_idx >= 0 && unsigned(idx.vn_idx) >= a.num_normals) {
                throw std::runtime_error("Invalid OBJ normal index");
            }
            if (idx.vt_idx >= 0 && unsigned(idx.vt_idx) >= a.num_texcoords) {
                throw std::runtime_error("Invalid OBJ UV index");
            }
            Key key{idx.v_idx, idx.vn_idx, idx.vt_idx};
            auto added = group.indices.emplace(key, unsigned(group.mesh.positions.size()));
            face[k] = added.first->second;
            if (added.second) {
                group.mesh.positions.push_back({a.vertices[3 * idx.v_idx],
                                                a.vertices[3 * idx.v_idx + 1],
                                                a.vertices[3 * idx.v_idx + 2]});
                group.mesh.normals.push_back(idx.vn_idx >= 0 ? Vec3{a.normals[3 * idx.vn_idx],
                                                                    a.normals[3 * idx.vn_idx + 1],
                                                                    a.normals[3 * idx.vn_idx + 2]}
                                                             : Vec3{});
                group.mesh.uv.push_back(
                    idx.vt_idx >= 0
                        ? Vec3{a.texcoords[2 * idx.vt_idx], a.texcoords[2 * idx.vt_idx + 1], 0}
                        : Vec3{});
                group.missingNormal |= idx.vn_idx < 0;
            }
        }
        group.mesh.faces.push_back(face);
    }
    for (auto& pair : groups) {
        if (pair.second.missingNormal) {
            pair.second.mesh.normals.clear();
        }
        scene.meshes.push_back(std::move(pair.second.mesh));
    }
    scene.dependencies = std::move(io.dependencies);
    for (auto& material : scene.materials) {
        for (auto* texture : {&material.diffuse, &material.normal}) {
            if (!texture->name.empty()) {
                scene.dependencies.insert(texture->name);
            }
        }
    }
    return scene;
}
} // namespace SourceModels
