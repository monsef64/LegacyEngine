#include "models/source_scene.hpp"
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
namespace SourceModels {
namespace {
std::string uriPath(const char* uri) {
    if (!uri) {
        throw std::runtime_error("Missing glTF URI");
    }
    std::string out;
    for (std::size_t i = 0; uri[i]; ++i) {
        if (uri[i] == '%') {
            auto hex = [](char c) {
                return c >= '0' && c <= '9'   ? c - '0'
                       : c >= 'a' && c <= 'f' ? c - 'a' + 10
                       : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                              : -1;
            };
            if (!uri[i + 1] || !uri[i + 2] || hex(uri[i + 1]) < 0 || hex(uri[i + 2]) < 0) {
                throw std::runtime_error("Invalid glTF URI escape");
            }
            out += char(hex(uri[i + 1]) * 16 + hex(uri[i + 2]));
            i += 2;
        } else {
            out += uri[i];
        }
    }
    return out;
}
DocumentBytes dataUri(const char* uri) {
    std::string s = uri ? uri : "";
    auto comma = s.find(',');
    if (s.rfind("data:", 0) != 0 || comma == std::string::npos ||
        s.substr(0, comma).find(";base64") == std::string::npos) {
        throw std::runtime_error("Expected base64 data URI");
    }
    DocumentBytes out;
    unsigned bits = 0, count = 0;
    bool padding = false;
    for (auto c : s.substr(comma + 1)) {
        if (c == '=') {
            padding = true;
            continue;
        }
        if (padding) {
            throw std::runtime_error("Invalid base64 padding");
        }
        const char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const char* p = std::strchr(alphabet, c);
        if (!p || c == '\0') {
            throw std::runtime_error("Invalid base64 data");
        }
        bits = (bits << 6) | unsigned(p - alphabet);
        count += 6;
        if (count >= 8) {
            count -= 8;
            out.push_back((bits >> count) & 255);
            if (out.size() > 256ull * 1024 * 1024) {
                throw std::runtime_error("Data URI exceeds file limit");
            }
        }
    }
    return out;
}
void values(const cgltf_accessor* a, std::size_t i, float* v, std::size_t n) {
    if (!a || i >= a->count || cgltf_num_components(a->type) != n ||
        !cgltf_accessor_read_float(a, i, v, n)) {
        throw std::runtime_error("Invalid glTF accessor");
    }
    for (std::size_t k = 0; k < n; ++k) {
        if (!std::isfinite(v[k])) {
            throw std::runtime_error("Non-finite glTF accessor");
        }
    }
}
const cgltf_accessor*
attribute(const cgltf_primitive& p, cgltf_attribute_type type, int index = 0) {
    for (std::size_t i = 0; i < p.attributes_count; ++i) {
        if (p.attributes[i].type == type && p.attributes[i].index == index) {
            return p.attributes[i].data;
        }
    }
    return nullptr;
}
} // namespace
Scene loadGltf(const std::filesystem::path& source) {
    auto input = readFile(source);
    cgltf_options options{};
    cgltf_data* parsed = nullptr;
    if (cgltf_parse(&options, input.data(), input.size(), &parsed) != cgltf_result_success) {
        throw std::runtime_error("cgltf could not parse model");
    }
    std::unique_ptr<cgltf_data, decltype(&cgltf_free)> owned(parsed, cgltf_free);
    auto& d = *parsed;
    Scene scene;
    if (d.nodes_count > 4096 || d.materials_count > 4096 || d.animations_count > 256) {
        throw std::runtime_error("glTF scene count limit exceeded");
    }
    for (std::size_t i = 0; i < d.extensions_required_count; ++i) {
        std::string ext = d.extensions_required[i];
        if (ext != "KHR_mesh_quantization" && ext != "KHR_materials_unlit" &&
            ext != "KHR_texture_transform") {
            throw std::runtime_error("Unsupported required glTF extension: " + ext);
        }
    }
    // Load companions ourselves: no network URIs, directory escapes or hidden filesystem reads.
    for (std::size_t i = 0; i < d.buffers_count; ++i) {
        auto& b = d.buffers[i];
        if (b.size > 256ull * 1024 * 1024) {
            throw std::runtime_error("glTF buffer exceeds file limit");
        }
        if (!b.uri) {
            if (i != 0 || !d.bin || d.bin_size < b.size) {
                throw std::runtime_error("Missing GLB buffer");
            }
            b.data = const_cast<void*>(d.bin);
            continue;
        }
        DocumentBytes bytes;
        if (std::string(b.uri).rfind("data:", 0) == 0) {
            bytes = dataUri(b.uri);
        } else {
            auto file = companion(source, uriPath(b.uri));
            scene.dependencies.insert(file);
            bytes = readFile(file);
        }
        if (bytes.size() < b.size) {
            throw std::runtime_error("Truncated glTF buffer");
        }
        b.data = std::malloc(bytes.size());
        if (!b.data) {
            throw std::bad_alloc();
        }
        std::memcpy(b.data, bytes.data(), bytes.size());
        b.data_free_method = cgltf_data_free_method_memory_free;
    }
    if (cgltf_validate(&d) != cgltf_result_success) {
        throw std::runtime_error("glTF validation failed");
    }
    for (std::size_t i = 0; i < d.buffer_views_count; ++i) {
        if (d.buffer_views[i].has_meshopt_compression) {
            throw std::runtime_error("Compressed glTF buffer views must be decoded before import");
        }
    }
    for (std::size_t i = 0; i < d.nodes_count; ++i) {
        auto& n = d.nodes[i];
        auto j = node(n.name ? n.name : "Node", n.parent ? int(n.parent - d.nodes) : -1);
        float matrix[16];
        cgltf_node_transform_local(&n, matrix);
        j["matrix"] = Json::array();
        for (float v : matrix) {
            if (!std::isfinite(v)) {
                throw std::runtime_error("Invalid glTF node matrix");
            }
            j["matrix"].push_back(v);
        }
        j["position"] = {n.translation[0], n.translation[1], n.translation[2]};
        j["rotation"] = {n.rotation[0], n.rotation[1], n.rotation[2], n.rotation[3]};
        j["scale"] = {n.scale[0], n.scale[1], n.scale[2]};
        if (n.has_matrix) {
            Vec3 x{matrix[0], matrix[1], matrix[2]}, y{matrix[4], matrix[5], matrix[6]},
                z{matrix[8], matrix[9], matrix[10]};
            float sx = std::sqrt(dot(x, x)), sy = std::sqrt(dot(y, y)), sz = std::sqrt(dot(z, z));
            if (dot(x, cross(y, z)) < 0) {
                sx = -sx;
            }
            if (std::abs(sx) < 1e-10f || sy < 1e-10f || sz < 1e-10f) {
                throw std::runtime_error("Degenerate glTF node matrix");
            }
            x = x * (1 / sx);
            y = y * (1 / sy);
            z = z * (1 / sz);
            Quat q;
            float trace = x.x + y.y + z.z;
            if (trace > 0) {
                float s = std::sqrt(trace + 1) * 2;
                q = {(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, s / 4};
            } else if (x.x > y.y && x.x > z.z) {
                float s = std::sqrt(1 + x.x - y.y - z.z) * 2;
                q = {s / 4, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s};
            } else if (y.y > z.z) {
                float s = std::sqrt(1 + y.y - x.x - z.z) * 2;
                q = {(y.x + x.y) / s, s / 4, (z.y + y.z) / s, (z.x - x.z) / s};
            } else {
                float s = std::sqrt(1 + z.z - x.x - y.y) * 2;
                q = {(z.x + x.z) / s, (z.y + y.z) / s, s / 4, (x.y - y.x) / s};
            }
            q = normalize(q);
            j["position"] = {matrix[12], matrix[13], matrix[14]};
            j["rotation"] = {q.x, q.y, q.z, q.w};
            j["scale"] = {sx, sy, sz};
        }
        // Matrix-authored nodes cannot legally be animation targets in glTF.
        scene.nodes.push_back(std::move(j));
        const cgltf_node* p = &n;
        std::size_t depth = 0;
        while (p) {
            if (++depth > d.nodes_count) {
                throw std::runtime_error("Cyclic glTF hierarchy");
            }
            p = p->parent;
        }
    }
    auto texture = [&](const cgltf_texture_view& view) {
        Texture out;
        if (!view.texture) {
            return out;
        }
        if (view.texcoord != 0 || view.has_transform) {
            throw std::runtime_error(
                "glTF textures currently require TEXCOORD_0 without KHR_texture_transform");
        }
        auto* image = view.texture->image;
        if (!image) {
            throw std::runtime_error("Unsupported glTF texture encoding");
        }
        out.name = image->mime_type && std::string(image->mime_type) == "image/jpeg" ? "image.jpg"
                                                                                     : "image.png";
        if (image->uri) {
            if (std::string(image->uri).rfind("data:", 0) == 0) {
                out.bytes = dataUri(image->uri);
            } else {
                auto file = companion(source, uriPath(image->uri));
                scene.dependencies.insert(file);
                out.name = file.string();
            }
        } else if (image->buffer_view) {
            auto* view = image->buffer_view;
            auto* start = cgltf_buffer_view_data(view);
            if (!start || view->size > 32ull * 1024 * 1024) {
                throw std::runtime_error("Invalid embedded glTF image");
            }
            out.bytes.assign(start, start + view->size);
        } else {
            throw std::runtime_error("Missing glTF image");
        }
        return out;
    };
    // Preserve all external image companions, including maps the engine shader
    // cannot display, when copying/exporting an original source model.
    for (std::size_t i = 0; i < d.images_count; ++i) {
        if (d.images[i].uri && std::string(d.images[i].uri).rfind("data:", 0) != 0) {
            scene.dependencies.insert(companion(source, uriPath(d.images[i].uri)));
        }
    }
    scene.materials.emplace_back();
    for (std::size_t i = 0; i < d.materials_count; ++i) {
        auto& m = d.materials[i];
        Material out;
        out.name = m.name ? m.name : "Material";
        auto& p = m.pbr_metallic_roughness;
        out.values.color = {p.base_color_factor[0], p.base_color_factor[1], p.base_color_factor[2]};
        out.values.alpha = p.base_color_factor[3];
        if (m.alpha_mode == cgltf_alpha_mode_blend || m.alpha_mode == cgltf_alpha_mode_mask) {
            out.values.shader = 2;
        }
        out.diffuse = texture(p.base_color_texture);
        out.normal = texture(m.normal_texture);
        if (out.values.shader == 0 && !out.normal.name.empty()) {
            out.values.shader = 1;
        }
        if (m.alpha_mode == cgltf_alpha_mode_mask) {
            scene.warnings += "glTF alpha-mask material uses engine transparent shader.\n";
        }
        scene.materials.push_back(std::move(out));
    }
    // Only instantiate nodes reachable from the selected scene (or all nodes if no scene exists).
    std::set<const cgltf_node*> selected;
    auto visit = [&](auto&& self, const cgltf_node* n) -> void {
        if (!selected.insert(n).second) {
            return;
        }
        for (std::size_t i = 0; i < n->children_count; ++i) {
            self(self, n->children[i]);
        }
    };
    if (d.scene) {
        for (std::size_t i = 0; i < d.scene->nodes_count; ++i) {
            visit(visit, d.scene->nodes[i]);
        }
    } else {
        for (std::size_t i = 0; i < d.nodes_count; ++i) {
            selected.insert(&d.nodes[i]);
        }
    }
    for (auto* n : selected) {
        if (!n->mesh) {
            continue;
        }
        if (n->has_mesh_gpu_instancing) {
            throw std::runtime_error("glTF GPU instancing extension is unsupported");
        }
        for (std::size_t p = 0; p < n->mesh->primitives_count; ++p) {
            const auto& primitive = n->mesh->primitives[p];
            if (primitive.has_draco_mesh_compression || primitive.targets_count) {
                throw std::runtime_error(
                    "Draco and morph targets are unsupported; export a skeletal/uncompressed glTF");
            }
            if (primitive.type != cgltf_primitive_type_triangles &&
                primitive.type != cgltf_primitive_type_triangle_strip &&
                primitive.type != cgltf_primitive_type_triangle_fan) {
                scene.warnings += "Skipped non-triangle glTF primitive.\n";
                continue;
            }
            auto* pos = attribute(primitive, cgltf_attribute_type_position);
            auto* normal = attribute(primitive, cgltf_attribute_type_normal);
            auto* uv = attribute(primitive, cgltf_attribute_type_texcoord);
            if (!pos || pos->count > maxModelVertices) {
                throw std::runtime_error("Invalid glTF vertex count");
            }
            Mesh mesh;
            mesh.node = int(n - d.nodes);
            mesh.name = n->mesh->name ? n->mesh->name : n->name ? n->name : "Mesh";
            mesh.material = primitive.material ? unsigned(primitive.material - d.materials) + 1 : 0;
            for (std::size_t v = 0; v < pos->count; ++v) {
                float a[4]{};
                values(pos, v, a, 3);
                mesh.positions.push_back({a[0], a[1], a[2]});
                if (normal) {
                    values(normal, v, a, 3);
                    mesh.normals.push_back({a[0], a[1], a[2]});
                }
                if (uv) {
                    values(uv, v, a, 2);
                    mesh.uv.push_back({a[0], 1 - a[1], 0});
                }
            }
            auto index = [&](std::size_t i) {
                auto id = primitive.indices ? cgltf_accessor_read_index(primitive.indices, i) : i;
                if (id >= pos->count) {
                    throw std::runtime_error("Invalid glTF triangle index");
                }
                return unsigned(id);
            };
            std::size_t count = primitive.indices ? primitive.indices->count : pos->count;
            if (count > maxModelVertices + 2) {
                throw std::runtime_error("glTF index count limit exceeded");
            }
            if (primitive.type == cgltf_primitive_type_triangles) {
                if (count % 3) {
                    throw std::runtime_error("Invalid glTF triangle list");
                }
                for (std::size_t i = 0; i < count; i += 3) {
                    mesh.faces.push_back({index(i), index(i + 1), index(i + 2)});
                }
            } else {
                for (std::size_t i = 2; i < count; ++i) {
                    auto a = primitive.type == cgltf_primitive_type_triangle_fan ? index(0)
                                                                                 : index(i - 2),
                         b = index(i - 1), c = index(i);
                    if (primitive.type == cgltf_primitive_type_triangle_strip && (i & 1)) {
                        std::swap(a, b);
                    }
                    if (a != b && b != c && a != c) {
                        mesh.faces.push_back({a, b, c});
                    }
                }
            }
            if (n->skin) {
                auto& skin = *n->skin;
                if (skin.joints_count > 4096) {
                    throw std::runtime_error("glTF bone limit exceeded");
                }
                for (std::size_t b = 0; b < skin.joints_count; ++b) {
                    Bone bone;
                    bone.node = int(skin.joints[b] - d.nodes);
                    bone.offset = identity();
                    if (skin.inverse_bind_matrices) {
                        float m[16];
                        values(skin.inverse_bind_matrices, b, m, 16);
                        for (int k = 0; k < 16; ++k) {
                            bone.offset[k] = m[k];
                        }
                    }
                    mesh.bones.push_back(std::move(bone));
                }
                bool foundWeights = false;
                for (int set = 0;; ++set) {
                    auto* joints = attribute(primitive, cgltf_attribute_type_joints, set);
                    auto* weights = attribute(primitive, cgltf_attribute_type_weights, set);
                    if (!joints && !weights) {
                        break;
                    }
                    if (!joints || !weights) {
                        throw std::runtime_error("Incomplete glTF skin attributes");
                    }
                    foundWeights = true;
                    for (std::size_t v = 0; v < pos->count; ++v) {
                        float w[4];
                        cgltf_uint ids[4];
                        values(weights, v, w, 4);
                        if (v >= joints->count || joints->type != cgltf_type_vec4 ||
                            !cgltf_accessor_read_uint(joints, v, ids, 4)) {
                            throw std::runtime_error("Invalid glTF joints");
                        }
                        for (int k = 0; k < 4; ++k) {
                            if (w[k] < 0 || ids[k] >= mesh.bones.size()) {
                                throw std::runtime_error("Invalid glTF influence");
                            }
                            if (w[k] > 0) {
                                mesh.bones[ids[k]].weights.push_back({unsigned(v), w[k]});
                            }
                        }
                    }
                }
                if (!foundWeights) {
                    throw std::runtime_error("Skinned glTF mesh has no joint weights");
                }
            }
            scene.meshes.push_back(std::move(mesh));
            if (scene.meshes.size() > 1024) {
                throw std::runtime_error("glTF mesh count exceeded");
            }
        }
    }
    std::size_t keyCount = 0;
    for (std::size_t i = 0; i < d.animations_count; ++i) {
        auto& animation = d.animations[i];
        Json channels = Json::array();
        std::map<int, Json> byNode;
        double duration = 0;
        for (std::size_t c = 0; c < animation.channels_count; ++c) {
            auto& channel = animation.channels[c];
            if (!channel.target_node) {
                continue;
            }
            if (channel.target_node->has_matrix) {
                throw std::runtime_error("glTF matrix-authored node cannot be animated");
            }
            const char* field =
                channel.target_path == cgltf_animation_path_type_translation ? "positions"
                : channel.target_path == cgltf_animation_path_type_rotation  ? "rotations"
                : channel.target_path == cgltf_animation_path_type_scale     ? "scales"
                                                                             : nullptr;
            if (!field) {
                throw std::runtime_error("glTF morph animation is unsupported");
            }
            auto& sampler = *channel.sampler;
            bool cubic = sampler.interpolation == cgltf_interpolation_type_cubic_spline;
            int components = channel.target_path == cgltf_animation_path_type_rotation ? 4 : 3;
            if (!sampler.input || !sampler.output || sampler.input->count == 0 ||
                sampler.input->count > 1000000 ||
                sampler.output->count != sampler.input->count * (cubic ? 3 : 1)) {
                throw std::runtime_error("Invalid glTF animation sampler");
            }
            int id = int(channel.target_node - d.nodes);
            auto& dest = byNode[id];
            if (dest.is_null()) {
                dest = {{"node", id},
                        {"positions", Json::array()},
                        {"rotations", Json::array()},
                        {"scales", Json::array()}};
            }
            auto& keys = dest[field];
            if (!keys.empty()) {
                throw std::runtime_error("Duplicate glTF animation target");
            }
            auto append = [&](float t, const float* v) {
                if (++keyCount > 1000000) {
                    throw std::runtime_error("Animation key count exceeded");
                }
                Json key = Json::array();
                key.push_back(t);
                for (int k = 0; k < components; ++k) {
                    key.push_back(v[k]);
                }
                keys.push_back(std::move(key));
            };
            float previous = -1;
            for (std::size_t k = 0; k < sampler.input->count; ++k) {
                float t;
                values(sampler.input, k, &t, 1);
                if (t < 0 || t <= previous || t > 86400) {
                    throw std::runtime_error("Invalid glTF key time");
                }
                float value[4]{};
                values(sampler.output, k * (cubic ? 3 : 1) + (cubic ? 1 : 0), value, components);
                if (k) {
                    float start = previous, span = t - start;
                    float from[4];
                    values(sampler.output,
                           (k - 1) * (cubic ? 3 : 1) + (cubic ? 1 : 0),
                           from,
                           components);
                    if (sampler.interpolation == cgltf_interpolation_type_step) {
                        float edge = std::nextafter(t, start);
                        if (edge > start) {
                            append(edge, from);
                        }
                    }
                    if (cubic) {
                        float out[4], in[4];
                        values(sampler.output, (k - 1) * 3 + 2, out, components);
                        values(sampler.output, k * 3, in, components);
                        for (double sample = double(start) + 1.0 / 60; sample < t;
                             sample += 1.0 / 60) {
                            float u = float((sample - start) / span), v[4]{};
                            for (int n = 0; n < components; ++n) {
                                v[n] = (2 * u * u * u - 3 * u * u + 1) * from[n] +
                                       (u * u * u - 2 * u * u + u) * span * out[n] +
                                       (-2 * u * u * u + 3 * u * u) * value[n] +
                                       (u * u * u - u * u) * span * in[n];
                            }
                            if (components == 4) {
                                auto q = normalize(Quat{v[0], v[1], v[2], v[3]});
                                v[0] = q.x;
                                v[1] = q.y;
                                v[2] = q.z;
                                v[3] = q.w;
                            }
                            append(float(sample), v);
                        }
                    }
                }
                append(t, value);
                previous = t;
                duration = std::max(duration, double(t));
            }
            if (cubic) {
                scene.warnings += "glTF cubic spline animation baked at 60 Hz plus source keys.\n";
            }
        }
        for (auto& p : byNode) {
            channels.push_back(std::move(p.second));
        }
        scene.animations.push_back({{"name", animation.name ? animation.name : "Animation"},
                                    {"duration", std::max(duration, 0.000001)},
                                    {"channels", std::move(channels)}});
    }
    return scene;
}
} // namespace SourceModels
