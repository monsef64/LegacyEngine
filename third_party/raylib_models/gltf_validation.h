// LegacyEngine adaptation: validate before upstream's unchecked typed copies.
// Unsupported raylib features are rejected, never silently truncated.
static int LegacyValidateGLTF(cgltf_data* data) {
    if (data->nodes_count > 4096) {
        return 0;
    }
    for (size_t n = 0; n < data->nodes_count; ++n) {
        const cgltf_node* parent = &data->nodes[n];
        size_t depth = 0;
        while (parent) {
            if (++depth > data->nodes_count) {
                return 0;
            }
            parent = parent->parent;
        }
    }
    if (cgltf_validate(data) != cgltf_result_success) {
        return 0;
    }
    for (size_t e = 0; e < data->extensions_required_count; ++e) {
        LegacyModelError("This raylib backend does not support required glTF extensions");
        return 0;
    }
    if (data->skins_count > 1) {
        LegacyModelError("Raylib import supports one glTF skin per model");
        return 0;
    }
    if (data->nodes_count > 4096 || data->meshes_count > 1024 || data->materials_count > 4096 ||
        data->animations_count > 256) {
        return 0;
    }
    for (size_t s = 0; s < data->skins_count; ++s) {
        cgltf_skin* skin = &data->skins[s];
        if (!skin->joints_count || skin->joints_count > 256) {
            LegacyModelError("Raylib import supports at most 256 bones");
            return 0;
        }
    }
    for (size_t m = 0; m < data->meshes_count; ++m) {
        for (size_t p = 0; p < data->meshes[m].primitives_count; ++p) {
            cgltf_primitive* primitive = &data->meshes[m].primitives[p];
            if (primitive->type != cgltf_primitive_type_triangles ||
                primitive->has_draco_mesh_compression || primitive->targets_count) {
                LegacyModelError(
                    "Raylib import requires triangle primitives without Draco or morph targets");
                return 0;
            }
            size_t vertices = 0;
            for (size_t a = 0; a < primitive->attributes_count; ++a) {
                cgltf_attribute* attribute = &primitive->attributes[a];
                cgltf_accessor* accessor = attribute->data;
                if ((attribute->type == cgltf_attribute_type_texcoord ||
                     attribute->type == cgltf_attribute_type_color) &&
                    attribute->index != 0) {
                    LegacyModelError("Raylib import supports one UV/color set per primitive");
                    return 0;
                }
                if (!accessor || !accessor->buffer_view || accessor->is_sparse ||
                    accessor->count > 1500000) {
                    return 0;
                }
                if (attribute->type == cgltf_attribute_type_position) {
                    if (accessor->type != cgltf_type_vec3 ||
                        accessor->component_type != cgltf_component_type_r_32f) {
                        LegacyModelError("Raylib backend requires float32 vec3 positions");
                        return 0;
                    }
                    vertices = accessor->count;
                }
                if (attribute->type == cgltf_attribute_type_joints) {
                    if (accessor->type != cgltf_type_vec4 ||
                        (accessor->component_type != cgltf_component_type_r_8u &&
                         accessor->component_type != cgltf_component_type_r_16u) ||
                        !data->skins_count) {
                        return 0;
                    }
                    for (size_t v = 0; v < accessor->count; ++v) {
                        cgltf_uint ids[4];
                        if (!cgltf_accessor_read_uint(accessor, v, ids, 4)) {
                            return 0;
                        }
                        for (size_t b = 0; b < 4; ++b) {
                            if (ids[b] >= data->skins[0].joints_count) {
                                return 0;
                            }
                        }
                    }
                }
                if (attribute->type == cgltf_attribute_type_weights &&
                    (accessor->type != cgltf_type_vec4 ||
                     (accessor->component_type != cgltf_component_type_r_8u &&
                      accessor->component_type != cgltf_component_type_r_16u &&
                      accessor->component_type != cgltf_component_type_r_32f))) {
                    return 0;
                }
                if ((attribute->type == cgltf_attribute_type_joints ||
                     attribute->type == cgltf_attribute_type_weights) &&
                    attribute->index != 0) {
                    LegacyModelError(
                        "Raylib import supports four bone influences per vertex (JOINTS_0/WEIGHTS_0 only)");
                    return 0;
                }
            }
            if (!vertices) {
                return 0;
            }
            for (size_t a = 0; a < primitive->attributes_count; ++a) {
                if (primitive->attributes[a].data->count != vertices) {
                    return 0;
                }
            }
            if (primitive->indices &&
                (primitive->indices->count % 3 || primitive->indices->is_sparse ||
                 !primitive->indices->buffer_view || primitive->indices->count > 1500000)) {
                return 0;
            }
            if (!primitive->indices && vertices % 3) {
                return 0;
            }
        }
    }
    size_t totalVertices = 0, totalIndices = 0, primitives = 0;
    for (size_t n = 0; n < data->nodes_count; ++n) {
        cgltf_mesh* mesh = data->nodes[n].mesh;
        if (!mesh) {
            continue;
        }
        for (size_t p = 0; p < mesh->primitives_count; ++p) {
            cgltf_primitive* primitive = &mesh->primitives[p];
            size_t vertices = 0;
            for (size_t a = 0; a < primitive->attributes_count; ++a) {
                if (primitive->attributes[a].type == cgltf_attribute_type_position) {
                    vertices = primitive->attributes[a].data->count;
                }
            }
            size_t indices = primitive->indices ? primitive->indices->count : vertices;
            if (vertices > 1500000 - totalVertices || indices > 1500000 - totalIndices ||
                ++primitives > 1024) {
                return 0;
            }
            totalVertices += vertices;
            totalIndices += indices;
        }
    }
    for (size_t m = 0; m < data->materials_count; ++m) {
        cgltf_material* material = &data->materials[m];
        if (material->has_pbr_specular_glossiness ||
            material->pbr_metallic_roughness.base_color_texture.has_transform ||
            material->normal_texture.has_transform ||
            material->pbr_metallic_roughness.base_color_texture.texcoord != 0 ||
            material->normal_texture.texcoord != 0) {
            LegacyModelError(
                "Raylib import requires metallic/roughness materials using TEXCOORD_0 without texture transforms");
            return 0;
        }
    }
    for (size_t v = 0; v < data->buffer_views_count; ++v) {
        if (data->buffer_views[v].has_meshopt_compression) {
            return 0;
        }
    }
    for (size_t a = 0; a < data->animations_count; ++a) {
        cgltf_animation* animation = &data->animations[a];
        float duration = 0;
        for (size_t c = 0; c < animation->channels_count; ++c) {
            cgltf_animation_channel* channel = &animation->channels[c];
            int found = 0;
            if (data->skins_count) {
                for (size_t b = 0; b < data->skins[0].joints_count; ++b) {
                    if (data->skins[0].joints[b] == channel->target_node) {
                        found = 1;
                    }
                }
            }
            if (!found || channel->target_path == cgltf_animation_path_type_weights) {
                LegacyModelError(
                    "Raylib import supports skeletal joint animations only; non-joint/morph animation is unsupported");
                return 0;
            }
            cgltf_accessor* input = channel->sampler->input;
            if (!input || !input->count || input->count > 1000000) {
                return 0;
            }
            cgltf_accessor* output = channel->sampler->output;
            size_t components = channel->target_path == cgltf_animation_path_type_rotation ? 4 : 3;
            if (input->type != cgltf_type_scalar ||
                input->component_type != cgltf_component_type_r_32f || !output ||
                output->component_type != cgltf_component_type_r_32f ||
                cgltf_num_components(output->type) != components ||
                output->count != input->count * (channel->sampler->interpolation ==
                                                         cgltf_interpolation_type_cubic_spline
                                                     ? 3
                                                     : 1)) {
                return 0;
            }
            float time = 0, previous = -1;
            for (size_t k = 0; k < input->count; ++k) {
                if (!cgltf_accessor_read_float(input, k, &time, 1) || !isfinite(time) || time < 0 ||
                    time <= previous || time > 86400) {
                    return 0;
                }
                previous = time;
            }
            if (time > duration) {
                duration = time;
            }
        }
        if (!(duration > 0)) {
            return 0;
        }
    }
    return 1;
}
