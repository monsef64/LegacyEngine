#include "memory/tracked_allocator.hpp"
#include "models/source_scene.hpp"
#include "ufbx.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>

namespace SourceModels {
namespace {
float scalar(double value) {
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max()) {
        throw std::runtime_error("Invalid FBX numeric value");
    }
    return float(value);
}
std::string label(ufbx_string value, const char* fallback = "") {
    if (value.length > 4096 ||
        (value.length && (!value.data || std::memchr(value.data, 0, value.length)))) {
        throw std::runtime_error("Invalid FBX label/path");
    }
    return value.length ? std::string(value.data, value.length) : fallback;
}
Json matrix(const ufbx_matrix& m) {
    return {scalar(m.m00),
            scalar(m.m10),
            scalar(m.m20),
            0,
            scalar(m.m01),
            scalar(m.m11),
            scalar(m.m21),
            0,
            scalar(m.m02),
            scalar(m.m12),
            scalar(m.m22),
            0,
            scalar(m.m03),
            scalar(m.m13),
            scalar(m.m23),
            1};
}
Vec3 vector(ufbx_vec3 v) {
    return {scalar(v.x), scalar(v.y), scalar(v.z)};
}
Quat rotation(ufbx_quat q) {
    auto value = Quat{scalar(q.x), scalar(q.y), scalar(q.z), scalar(q.w)};
    if (value.x * value.x + value.y * value.y + value.z * value.z + value.w * value.w < 1e-20f) {
        throw std::runtime_error("Invalid FBX rotation");
    }
    return normalize(value);
}
void* alloc(void*, size_t bytes) {
    return LowMemory::ownedAllocate(LowMemory::Tag::Documents, bytes, alignof(std::max_align_t));
}
void* realloc(void*, void* old, size_t, size_t bytes) {
    return old ? LowMemory::ownedReallocate(old, bytes) : alloc(nullptr, bytes);
}
void free(void*, void* pointer, size_t) {
    LowMemory::ownedFree(pointer);
}
ufbx_allocator_opts allocator() {
    ufbx_allocator_opts result{};
    result.allocator.alloc_fn = alloc;
    result.allocator.realloc_fn = realloc;
    result.allocator.free_fn = free;
    result.memory_limit = SIZE_MAX;
    result.allocation_limit = SIZE_MAX;
    return result;
}
bool denyExternal(void*, ufbx_stream*, const char*, size_t, const ufbx_open_file_info*) {
    return false;
}
std::runtime_error failure(const char* operation, const ufbx_error& error) {
    char text[2048]{};
    ufbx_format_error(text, sizeof(text), &error);
    return std::runtime_error(std::string(operation) + ": " + text);
}
const ufbx_texture* fileTexture(const ufbx_material_map& map) {
    if (!map.texture_enabled || !map.texture) {
        return nullptr;
    }
    auto* texture = map.texture;
    if (texture->type != UFBX_TEXTURE_FILE) {
        if (texture->file_textures.count != 1) {
            throw std::runtime_error("Layered/procedural FBX textures are unsupported");
        }
        texture = texture->file_textures.data[0];
    }
    return texture;
}
Texture texture(const std::filesystem::path& source, const ufbx_texture* value, Scene& scene) {
    if (!value) {
        return {};
    }
    Texture out;
    auto name = label(value->relative_filename);
    if (name.empty()) {
        name = label(value->filename);
    }
    if (value->content.size) {
        if (!value->content.data || value->content.size > 32 * 1024 * 1024) {
            throw std::runtime_error("FBX embedded image exceeds file limit");
        }
        auto extension = AssetManager::extension(name);
        const auto* data = static_cast<const unsigned char*>(value->content.data);
        if (extension.empty()) {
            if (value->content.size >= 8 && !std::memcmp(data, "\x89PNG\r\n\x1a\n", 8)) {
                extension = ".png";
            } else if (value->content.size >= 3 && data[0] == 255 && data[1] == 216 &&
                       data[2] == 255) {
                extension = ".jpg";
            } else {
                throw std::runtime_error("Unknown FBX embedded image encoding");
            }
        }
        out.name = "image" + extension;
        out.bytes.assign(data, data + value->content.size);
    } else {
        const auto file = companion(source, name);
        std::error_code ec;
        const auto status = std::filesystem::status(file, ec);
        if (status.type() == std::filesystem::file_type::not_found &&
            (!ec || ec == std::errc::no_such_file_or_directory)) {
            scene.warnings += "Missing optional FBX texture: " + name + "\n";
            return {};
        }
        if (ec) {
            throw std::filesystem::filesystem_error("Cannot inspect FBX texture", file, ec);
        }
        // Validate companions now; the cooker reads their bytes when embedding.
        auto bytes = readFile(file, 32 * 1024 * 1024);
        (void)bytes;
        scene.dependencies.insert(file);
        out.name = file.string();
    }
    return out;
}
struct Mapping {
    const ufbx_texture* diffuse = nullptr;
    const ufbx_texture* normal = nullptr;
    const ufbx_texture* coordinates() const {
        return diffuse ? diffuse : normal;
    }
};
bool sameMapping(const ufbx_texture& a, const ufbx_texture& b) {
    if (label(a.uv_set) != label(b.uv_set)) {
        return false;
    }
    for (unsigned i = 0; i < 12; ++i) {
        if (std::abs(a.uv_to_texture.v[i] - b.uv_to_texture.v[i]) > 1e-8) {
            return false;
        }
    }
    return true;
}
const ufbx_vertex_vec2* uvSet(const ufbx_mesh& mesh, const ufbx_texture* texture) {
    if (!texture || !texture->uv_set.length) {
        return &mesh.vertex_uv;
    }
    auto name = label(texture->uv_set);
    for (const auto& set : mesh.uv_sets) {
        if (label(set.name) == name) {
            return &set.vertex_uv;
        }
    }
    throw std::runtime_error("FBX material references a missing UV set");
}
} // namespace

Scene loadFbx(const std::filesystem::path& source) {
    auto bytes = readFile(source);
    ufbx_load_opts options{};
    options.temp_allocator = allocator();
    options.result_allocator = allocator();
    options.file_format = UFBX_FILE_FORMAT_FBX; // Never auto-detect OBJ/other formats as FBX.
    options.strict = true;
    options.generate_missing_normals = true;
    options.use_blender_pbr_material = true;
    options.load_external_files = false;
    options.open_file_cb.fn = denyExternal;
    options.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_HELPER_NODES;
    options.inherit_mode_handling = UFBX_INHERIT_MODE_HANDLING_HELPER_NODES;
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1;
    ufbx_error error{};
    std::unique_ptr<ufbx_scene, decltype(&ufbx_free_scene)> owned(
        ufbx_load_memory(bytes.data(), bytes.size(), &options, &error), ufbx_free_scene);
    if (!owned) {
        throw failure("Cannot load FBX", error);
    }
    // ufbx owns its parsed scene, not the supplied input buffer.
    decltype(bytes){}.swap(bytes);
    const auto& data = *owned;
    if (data.nodes.count > 4096 || data.meshes.count > 1024 || data.materials.count >= 4096 ||
        data.anim_stacks.count > 256) {
        throw std::runtime_error("FBX scene count limit exceeded");
    }
    Scene result;
    for (const auto* node : data.nodes) {
        if (node->typed_id != result.nodes.size()) {
            throw std::runtime_error("Invalid FBX node identity");
        }
        auto entry = SourceModels::node(label(node->name, "Node"),
                                        node->parent ? int(node->parent->typed_id) : -1);
        const auto p = vector(node->local_transform.translation),
                   s = vector(node->local_transform.scale);
        const auto q = rotation(node->local_transform.rotation);
        entry["position"] = {p.x, p.y, p.z};
        entry["scale"] = {s.x, s.y, s.z};
        entry["rotation"] = {q.x, q.y, q.z, q.w};
        entry["matrix"] = matrix(node->node_to_parent);
        result.nodes.push_back(std::move(entry));
    }
    result.materials.emplace_back(); // Index zero is the missing-material default.
    std::vector<Mapping> mappings(1);
    for (const auto* material : data.materials) {
        if (material->typed_id + 1 != result.materials.size()) {
            throw std::runtime_error("Invalid FBX material identity");
        }
        Material value;
        value.name = label(material->name, "Material");
        const auto& base = material->pbr.base_color.has_value ? material->pbr.base_color
                                                              : material->fbx.diffuse_color;
        const auto& normal =
            material->pbr.normal_map.texture ? material->pbr.normal_map : material->fbx.normal_map;
        const auto tint = vector(base.value_vec3);
        const float factor = material->pbr.base_factor.has_value
                                 ? scalar(material->pbr.base_factor.value_real)
                                 : 1.f;
        value.values.color = base.has_value ? tint * factor : Vec3{1, 1, 1};
        value.values.alpha =
            material->pbr.opacity.has_value ? scalar(material->pbr.opacity.value_real) : 1.f;
        Mapping mapping{fileTexture(base), fileTexture(normal)};
        value.diffuse = texture(source, mapping.diffuse, result);
        value.normal = texture(source, mapping.normal, result);
        if (value.diffuse.name.empty()) {
            mapping.diffuse = nullptr;
        }
        if (value.normal.name.empty()) {
            mapping.normal = nullptr;
        }
        if (mapping.diffuse && mapping.normal && !sameMapping(*mapping.diffuse, *mapping.normal)) {
            throw std::runtime_error("FBX diffuse and normal maps must share their UV mapping");
        }
        value.values.shader = value.values.alpha < 1 ? 2 : mapping.normal ? 1 : 0;
        if (!validMaterial(value.values)) {
            throw std::runtime_error("Invalid FBX material values");
        }
        result.materials.push_back(std::move(value));
        mappings.push_back(mapping);
    }
    std::size_t emitted = 0;
    for (const auto* node : data.nodes) {
        const auto* mesh = node->mesh;
        if (!mesh || !mesh->num_triangles) {
            continue;
        }
        if (mesh->num_triangles > (maxModelVertices - emitted) / 3 ||
            mesh->num_indices > maxModelVertices ||
            mesh->max_face_triangles > maxModelVertices / 3) {
            throw std::runtime_error("FBX geometry count limit exceeded");
        }
        emitted += mesh->num_triangles * 3;
        if (mesh->blend_deformers.count || mesh->cache_deformers.count) {
            throw std::runtime_error("FBX morph targets and geometry caches are unsupported");
        }
        if (mesh->skin_deformers.count > 1) {
            throw std::runtime_error("Multiple FBX skin deformers on one mesh are unsupported");
        }
        const ufbx_skin_deformer* skin =
            mesh->skin_deformers.count ? mesh->skin_deformers.data[0] : nullptr;
        if (skin && ((skin->skinning_method != UFBX_SKINNING_METHOD_LINEAR &&
                      skin->skinning_method != UFBX_SKINNING_METHOD_RIGID) ||
                     skin->clusters.count > 4096 || skin->max_weights_per_vertex > 4096)) {
            throw std::runtime_error("Unsupported FBX skinning method/influence count");
        }
        std::map<unsigned, Mesh> groups;
        std::vector<uint32_t> indices(mesh->max_face_triangles * 3);
        for (std::size_t f = 0; f < mesh->faces.count; ++f) {
            const auto face = mesh->faces.data[f];
            if (face.num_indices < 3) {
                continue;
            }
            if (mesh->face_hole.count && mesh->face_hole.data[f]) {
                throw std::runtime_error("FBX polygon holes must be triangulated before import");
            }
            unsigned mat = 0;
            if (node->materials.count) {
                const auto local = mesh->face_material.count ? mesh->face_material.data[f] : 0;
                if (local >= node->materials.count) {
                    throw std::runtime_error("Invalid FBX face material");
                }
                mat = node->materials.data[local]->typed_id + 1;
                if (mat >= result.materials.size()) {
                    throw std::runtime_error("Invalid FBX material reference");
                }
            }
            auto found = groups.find(mat);
            if (found == groups.end()) {
                Mesh part;
                part.name = label(mesh->name, label(node->name, "Mesh").c_str());
                part.node = int(node->typed_id);
                part.material = mat;
                if (skin) {
                    for (const auto* cluster : skin->clusters) {
                        if (!cluster->bone_node ||
                            cluster->bone_node->typed_id >= data.nodes.count) {
                            throw std::runtime_error("Missing FBX bone node");
                        }
                        Bone bone;
                        bone.node = int(cluster->bone_node->typed_id);
                        bone.offset = matrix(cluster->geometry_to_bone);
                        part.bones.push_back(std::move(bone));
                    }
                }
                found = groups.emplace(mat, std::move(part)).first;
            }
            auto& part = found->second;
            const auto count = ufbx_triangulate_face(indices.data(), indices.size(), mesh, face);
            if (count > mesh->max_face_triangles || !count) {
                throw std::runtime_error("Cannot triangulate FBX polygon");
            }
            const auto* mapping = mappings[mat].coordinates();
            const auto* uv = uvSet(*mesh, mapping);
            if (mapping && !uv->exists) {
                throw std::runtime_error("Textured FBX mesh has no UV coordinates");
            }
            for (uint32_t t = 0; t < count; ++t) {
                std::array<unsigned, 3> triangle{};
                for (unsigned c = 0; c < 3; ++c) {
                    const auto index = indices[t * 3 + c];
                    if (index >= mesh->num_indices) {
                        throw std::runtime_error("Invalid FBX polygon index");
                    }
                    const auto vertex = mesh->vertex_indices.data[index];
                    if (vertex >= mesh->num_vertices || part.positions.size() >= maxModelVertices) {
                        throw std::runtime_error("Invalid FBX vertex/count");
                    }
                    triangle[c] = unsigned(part.positions.size());
                    part.positions.push_back(
                        vector(ufbx_get_vertex_vec3(&mesh->vertex_position, index)));
                    part.normals.push_back(
                        vector(ufbx_get_vertex_vec3(&mesh->vertex_normal, index)));
                    ufbx_vec2 coord{};
                    if (uv->exists) {
                        coord = ufbx_get_vertex_vec2(uv, index);
                    }
                    if (mapping && mapping->has_uv_transform) {
                        auto transformed =
                            ufbx_transform_position(&mapping->uv_to_texture, {coord.x, coord.y, 0});
                        coord = {transformed.x, transformed.y};
                    }
                    part.uv.push_back({scalar(coord.x), scalar(coord.y), 0});
                    if (skin) {
                        if (vertex >= skin->vertices.count) {
                            throw std::runtime_error("Missing FBX skin vertex");
                        }
                        const auto influence = skin->vertices.data[vertex];
                        if (influence.weight_begin > skin->weights.count ||
                            influence.num_weights > skin->weights.count - influence.weight_begin) {
                            throw std::runtime_error("Invalid FBX skin weight range");
                        }
                        for (uint32_t w = 0; w < influence.num_weights; ++w) {
                            const auto weight = skin->weights.data[influence.weight_begin + w];
                            const float amount = scalar(weight.weight);
                            if (weight.cluster_index >= part.bones.size() || amount < 0) {
                                throw std::runtime_error("Invalid FBX skin influence");
                            }
                            if (amount > 0) {
                                part.bones[weight.cluster_index].weights.push_back(
                                    {triangle[c], amount});
                            }
                        }
                    }
                }
                part.faces.push_back(triangle);
            }
        }
        for (auto& entry : groups) {
            if (result.meshes.size() >= 1024) {
                throw std::runtime_error("FBX mesh/material group limit exceeded");
            }
            result.meshes.push_back(std::move(entry.second));
        }
        if (mesh->vertex_color.exists) {
            result.warnings +=
                "FBX vertex colors are not reproduced by the engine material shader.\n";
        }
    }
    std::size_t keys = 0;
    for (const auto* stack : data.anim_stacks) {
        const double sourceDuration = stack->time_end - stack->time_begin;
        if (!std::isfinite(sourceDuration) || sourceDuration <= 0 || sourceDuration > 86400) {
            throw std::runtime_error("Invalid FBX animation time range");
        }
        ufbx_bake_opts bakeOptions{};
        bakeOptions.temp_allocator = allocator();
        bakeOptions.result_allocator = allocator();
        bakeOptions.trim_start_time = true;
        bakeOptions.resample_rate = 60;
        std::unique_ptr<ufbx_baked_anim, decltype(&ufbx_free_baked_anim)> baked(
            ufbx_bake_anim(&data, stack->anim, &bakeOptions, &error), ufbx_free_baked_anim);
        if (!baked) {
            throw failure("Cannot bake FBX animation", error);
        }
        const double begin = baked->playback_time_begin, end = baked->playback_time_end;
        const float duration = scalar(end - begin);
        if (duration <= 0 || duration > 86400) {
            throw std::runtime_error("FBX animation duration must be in (0, 86400] seconds");
        }
        Json channels = Json::array();
        for (const auto& animated : baked->nodes) {
            if (animated.typed_id >= data.nodes.count) {
                throw std::runtime_error("Invalid FBX animated node");
            }
            Json channel = {{"node", animated.typed_id},
                            {"positions", Json::array()},
                            {"rotations", Json::array()},
                            {"scales", Json::array()}};
            auto vectors = [&](const char* field, ufbx_baked_vec3_list samples) {
                if (!samples.count) {
                    return;
                }
                auto append = [&](double time, ufbx_vec3 value) {
                    if (++keys > 1000000) {
                        throw std::runtime_error("FBX animation key count limit exceeded");
                    }
                    const auto v = vector(value);
                    channel[field].push_back({scalar(time - begin), v.x, v.y, v.z});
                };
                append(begin, ufbx_evaluate_baked_vec3(samples, begin));
                for (const auto& key : samples) {
                    if (key.time > begin && key.time < end) {
                        append(key.time, key.value);
                    }
                }
                append(end, ufbx_evaluate_baked_vec3(samples, end));
            };
            vectors("positions", animated.translation_keys);
            vectors("scales", animated.scale_keys);
            if (animated.rotation_keys.count) {
                auto append = [&](double time, ufbx_quat value) {
                    if (++keys > 1000000) {
                        throw std::runtime_error("FBX animation key count limit exceeded");
                    }
                    const auto q = rotation(value);
                    channel["rotations"].push_back({scalar(time - begin), q.x, q.y, q.z, q.w});
                };
                append(begin, ufbx_evaluate_baked_quat(animated.rotation_keys, begin));
                for (const auto& key : animated.rotation_keys) {
                    if (key.time > begin && key.time < end) {
                        append(key.time, key.value);
                    }
                }
                append(end, ufbx_evaluate_baked_quat(animated.rotation_keys, end));
            }
            channels.push_back(std::move(channel));
        }
        result.animations.push_back({{"name", label(stack->name, "Animation")},
                                     {"duration", duration},
                                     {"channels", std::move(channels)}});
        if (baked->elements.count) {
            result.warnings += "FBX non-transform animation properties are not reproduced.\n";
        }
    }
    result.warnings +=
        "FBX materials use diffuse/alpha/normal approximation, not full FBX/PBR shading; transform curves are baked at 60 Hz where needed.\n";
    return result;
}
} // namespace SourceModels
