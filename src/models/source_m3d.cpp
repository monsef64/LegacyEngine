#include "models/skeleton_pose.hpp"
#include "models/source_scene.hpp"
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <memory>
#define M3D_IMPLEMENTATION
#define M3D_ASCII
#include "m3d.h"
namespace SourceModels {
namespace {
struct Input {
    std::filesystem::path source;
    std::set<std::filesystem::path> files;
    std::exception_ptr error;
};
thread_local Input* currentM3d = nullptr;
unsigned char* m3dRead(char* name, unsigned int* size) {
    *size = 0;
    try {
        auto file = companion(currentM3d->source, name);
        if (!std::filesystem::exists(file)) {
            return nullptr; // m3d may probe basename.png then basename
        }
        auto bytes = readFile(file, 32 * 1024 * 1024);
        auto* out = static_cast<unsigned char*>(std::malloc(bytes.size() + 1));
        if (!out) {
            throw std::bad_alloc();
        }
        std::memcpy(out, bytes.data(), bytes.size());
        out[bytes.size()] = 0;
        *size = unsigned(bytes.size());
        currentM3d->files.insert(file);
        return out;
    } catch (...) {
        currentM3d->error = std::current_exception();
        return nullptr;
    }
}
Texture image(const m3dtx_t& texture) {
    Texture out;
    out.name = "image.tga";
    auto count = std::size_t(texture.w) * texture.h;
    if (!texture.d || !texture.w || !texture.h || texture.w > 16384 || texture.h > 16384 ||
        count > (32 * 1024 * 1024 - 18) / 4 || texture.f < 1 || texture.f > 4) {
        throw std::runtime_error("Invalid M3D texture");
    }
    out.bytes.resize(18 + count * 4);
    out.bytes[2] = 2;
    out.bytes[12] = texture.w & 255;
    out.bytes[13] = texture.w >> 8;
    out.bytes[14] = texture.h & 255;
    out.bytes[15] = texture.h >> 8;
    out.bytes[16] = 32;
    out.bytes[17] = 0x28;
    for (std::size_t i = 0; i < count; ++i) {
        auto* p = texture.d + i * texture.f;
        auto* q = out.bytes.data() + 18 + 4 * i;
        q[0] = texture.f <= 2 ? p[0] : p[2];
        q[1] = texture.f <= 2 ? p[0] : p[1];
        q[2] = p[0];
        q[3] = texture.f == 2 ? p[1] : texture.f == 4 ? p[3] : 255;
    }
    return out;
}
Json matrix(const Mat4& value) {
    Json out = Json::array();
    for (auto v : value.m) {
        out.push_back(v);
    }
    return out;
}
} // namespace
Scene loadM3d(const std::filesystem::path& source) {
    auto bytes = readFile(source);
    if (bytes.size() < 8) {
        throw std::runtime_error("Truncated M3D file");
    }
    if (!std::memcmp(bytes.data(), "3DMO", 4)) {
        auto size = std::uint32_t(bytes[4]) | (std::uint32_t(bytes[5]) << 8) |
                    (std::uint32_t(bytes[6]) << 16) | (std::uint32_t(bytes[7]) << 24);
        if (size != bytes.size()) {
            throw std::runtime_error("M3D length mismatch");
        }
    } else if (std::memcmp(bytes.data(), "3dmo", 4)) {
        throw std::runtime_error("Invalid M3D signature");
    }
    bytes.push_back(0);
    Input input;
    input.source = source;
    struct Scope {
        Input* previous;
        Scope(Input& value) : previous(currentM3d) {
            currentM3d = &value;
        }
        ~Scope() {
            currentM3d = previous;
        }
    } scope(input);
    std::unique_ptr<m3d_t, decltype(&m3d_free)> owned(
        m3d_load(bytes.data(), m3dRead, std::free, nullptr), m3d_free);
    if (input.error) {
        std::rethrow_exception(input.error);
    }
    if (!owned || owned->errcode != M3D_SUCCESS) {
        throw std::runtime_error("m3d.h could not fully decode model");
    }
    auto& d = *owned;
    if (d.numbone > 4095 || d.numvertex > maxModelVertices || d.numface > maxModelVertices / 3 ||
        d.nummaterial > 4096 || d.numaction > 256) {
        throw std::runtime_error("M3D scene count limit exceeded");
    }
    if (!std::isfinite(d.scale) || d.scale <= 0 || d.scale > 1000000) {
        throw std::runtime_error("Invalid M3D scale");
    }
    Scene scene;
    scene.dependencies = std::move(input.files);
    scene.nodes.push_back(node(d.name ? d.name : source.stem().string()));
    auto position = [&](M3D_INDEX id) {
        if (id >= d.numvertex) {
            throw std::runtime_error("Invalid M3D position");
        }
        auto v = d.vertex[id];
        return Vec3{float(v.x * d.scale), float(v.y * d.scale), float(v.z * d.scale)};
    };
    auto rotation = [&](M3D_INDEX id) {
        if (id >= d.numvertex) {
            throw std::runtime_error("Invalid M3D rotation");
        }
        auto v = d.vertex[id];
        return normalize(Quat{float(v.x), float(v.y), float(v.z), float(v.w)});
    };
    DocumentArray<Mat4> bindGlobals;
    bindGlobals.push_back(transformMatrix({}, Quat{}, {1, 1, 1}));
    for (unsigned b = 0; b < d.numbone; ++b) {
        const auto& bone = d.bone[b];
        if (bone.parent != M3D_UNDEF && bone.parent >= b) {
            throw std::runtime_error("M3D bones must be parent-before-child");
        }
        auto p = position(bone.pos);
        auto r = rotation(bone.ori);
        auto j = node(bone.name ? bone.name : "Bone",
                      bone.parent == M3D_UNDEF ? 0 : int(bone.parent) + 1);
        j["position"] = {p.x, p.y, p.z};
        j["rotation"] = {r.x, r.y, r.z, r.w};
        const auto local = transformMatrix(p, r, {1, 1, 1});
        j["matrix"] = matrix(local);
        bindGlobals.push_back(
            multiply(bindGlobals[bone.parent == M3D_UNDEF ? 0 : bone.parent + 1], local));
        scene.nodes.push_back(std::move(j));
    }
    scene.materials.emplace_back();
    for (unsigned i = 0; i < d.nummaterial; ++i) {
        auto& sourceMaterial = d.material[i];
        Material m;
        m.name = sourceMaterial.name ? sourceMaterial.name : "Material";
        for (unsigned j = 0; j < sourceMaterial.numprop; ++j) {
            auto& p = sourceMaterial.prop[j];
            if (p.type == m3dp_Kd) {
                auto color = p.value.color;
                m.values.color = {float(color & 255) / 255,
                                  float((color >> 8) & 255) / 255,
                                  float((color >> 16) & 255) / 255};
                m.values.alpha = float(color >> 24) / 255;
            }
            if (p.type == m3dp_d) {
                m.values.alpha = p.value.fnum;
            }
            if (p.type == m3dp_map_Kd || p.type == m3dp_map_N || p.type == m3dp_map_Km) {
                if (p.value.textureid >= d.numtexture) {
                    throw std::runtime_error("Invalid M3D texture index");
                }
                auto t = image(d.texture[p.value.textureid]);
                if (p.type == m3dp_map_Kd) {
                    m.diffuse = std::move(t);
                } else {
                    m.normal = std::move(t);
                }
            }
        }
        if (m.values.alpha < 1) {
            m.values.shader = 2;
        } else if (!m.normal.name.empty()) {
            m.values.shader = 1;
        }
        scene.materials.push_back(std::move(m));
    }
    struct Group {
        Mesh mesh;
        bool missingNormal = false;
    };
    std::map<unsigned, Group> groups;
    for (unsigned f = 0; f < d.numface; ++f) {
        auto& face = d.face[f];
        unsigned material = face.materialid == M3D_UNDEF ? 0 : unsigned(face.materialid) + 1;
        if (material >= scene.materials.size()) {
            throw std::runtime_error("Invalid M3D material");
        }
        auto& g = groups[material];
        auto& mesh = g.mesh;
        mesh.material = material;
        mesh.name = "Mesh " + std::to_string(material);
        if (mesh.bones.empty() && d.numbone) {
            for (unsigned b = 0; b < d.numbone; ++b) {
                Bone bone;
                bone.node = int(b) + 1;
                bone.offset = matrix(inverseModelAffine(bindGlobals[b + 1]));
                mesh.bones.push_back(std::move(bone));
            }
        }
        std::array<unsigned, 3> indices{};
        for (int k = 0; k < 3; ++k) {
            auto id = face.vertex[k];
            auto p = position(id);
            indices[k] = unsigned(mesh.positions.size());
            mesh.positions.push_back(p);
            if (face.normal[k] == M3D_UNDEF) {
                g.missingNormal = true;
                mesh.normals.push_back({});
            } else {
                if (face.normal[k] >= d.numvertex) {
                    throw std::runtime_error("Invalid M3D normal");
                }
                auto n = d.vertex[face.normal[k]];
                mesh.normals.push_back({float(n.x), float(n.y), float(n.z)});
            }
            Vec3 uv{};
            if (face.texcoord[k] != M3D_UNDEF) {
                if (face.texcoord[k] >= d.numtmap) {
                    throw std::runtime_error("Invalid M3D UV");
                }
                auto t = d.tmap[face.texcoord[k]];
                uv = {float(t.u), float(t.v), 0};
            }
            mesh.uv.push_back(uv);
            auto skin = d.vertex[id].skinid;
            if (skin != M3D_UNDEF) {
                if (skin >= d.numskin) {
                    throw std::runtime_error("Invalid M3D skin");
                }
                for (int b = 0; b < M3D_NUMBONE; ++b) {
                    auto joint = d.skin[skin].boneid[b];
                    auto weight = d.skin[skin].weight[b];
                    if (joint == M3D_UNDEF || weight == 0) {
                        continue;
                    }
                    if (joint >= mesh.bones.size() || !std::isfinite(weight) || weight < 0) {
                        throw std::runtime_error("Invalid M3D skin influence");
                    }
                    mesh.bones[joint].weights.push_back({indices[k], float(weight)});
                }
            }
        }
        mesh.faces.push_back(indices);
    }
    for (auto& p : groups) {
        if (p.second.missingNormal) {
            p.second.mesh.normals.clear();
        }
        scene.meshes.push_back(std::move(p.second.mesh));
    }
    std::size_t keys = 0;
    for (unsigned a = 0; a < d.numaction; ++a) {
        auto& action = d.action[a];
        if (!action.durationmsec || action.durationmsec > 86400000 || action.numframe > 1000000) {
            throw std::runtime_error("Invalid M3D animation duration/count");
        }
        Json channels = Json::array();
        for (unsigned b = 0; b < d.numbone; ++b) {
            channels.push_back({{"node", b + 1},
                                {"positions", Json::array()},
                                {"rotations", Json::array()},
                                {"scales", Json::array()}});
        }
        std::unique_ptr<m3dtr_t, decltype(&std::free)> frame(nullptr, std::free);
        unsigned previous = 0;
        for (unsigned f = 0; f < action.numframe; ++f) {
            auto time = action.frame[f].msec;
            if (time > action.durationmsec || (f && time <= previous)) {
                throw std::runtime_error("Invalid M3D frame time");
            }
            previous = time;
            auto* working = m3d_frame(&d, a, f, frame.get());
            if (!working || d.errcode != M3D_SUCCESS) {
                throw std::runtime_error("Invalid M3D animation frame");
            }
            if (working != frame.get()) {
                frame.reset(working);
            }
            for (unsigned b = 0; b < d.numbone; ++b) {
                if ((keys += 2) > 1000000) {
                    throw std::runtime_error("M3D animation key limit exceeded");
                }
                auto p = position(working[b].pos);
                auto r = rotation(working[b].ori);
                double t = time / 1000.;
                channels[b]["positions"].push_back({t, p.x, p.y, p.z});
                channels[b]["rotations"].push_back({t, r.x, r.y, r.z, r.w});
            }
        }
        scene.animations.push_back({{"name", action.name ? action.name : "Animation"},
                                    {"duration", action.durationmsec / 1000.},
                                    {"channels", std::move(channels)}});
    }
    return scene;
}
} // namespace SourceModels
