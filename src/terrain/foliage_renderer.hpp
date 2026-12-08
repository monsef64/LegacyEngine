#include "core/streaming_budget.hpp"
#include "project/layers.hpp"
#pragma once
#include "core/frustum.hpp"
#include "core/hierarchy.hpp"
#include "core/worker_pool.hpp"
#include "effects/wind_render.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "models/tree_lod.hpp"
#include "rendering/material_textures.hpp"
#include "rendering/shader_data.hpp"
#include <glad/gl.h>
#include <map>

class FoliageRenderer {
    struct Part {
        GLuint vao = 0, vbo = 0;
        GLsizei count = 0;
        MaterialProperties material;
        mutable LowMemory::ResourceLease textureLease;
        float radius = 1;
        struct Lod {
            GLuint vao = 0, vbo = 0;
            GLsizei count = 0;
        };
        mutable std::array<Lod, 3> lods{};
        mutable std::shared_ptr<MeshData> lodSource;
        mutable std::future<TreeLodMeshes> lodPending;
        mutable std::optional<TreeLodMeshes> lodReady;
        std::filesystem::path lodCache;
        std::vector<std::string> dependencies;
    };
    struct Instance {
        Vec3 position;
        float scale, yaw;
    };
    using Parts = std::vector<Part>;
    std::map<std::string, std::shared_ptr<Parts>> cache_;
    ResourceBudget::Usage memoryUsage() const {
        ResourceBudget::Usage usage;
        for (const auto& entry : cache_) {
            usage.cpu += sizeof(Parts) + entry.second->capacity() * sizeof(Part);
            for (const auto& part : *entry.second) {
                usage.gpu += std::size_t(part.count) * sizeof(Vertex);
                for (const auto& lod : part.lods) {
                    usage.gpu += std::size_t(lod.count) * sizeof(Vertex);
                }
                if (part.lodSource) {
                    usage.cpu += part.lodSource->vertices.capacity() * sizeof(Vertex);
                }
                if (part.lodReady) {
                    for (const auto& mesh : *part.lodReady) {
                        usage.cpu += mesh.vertices.capacity() * sizeof(Vertex);
                    }
                }
            }
        }
        return usage;
    }
    ResourceBudget::Usage trimBudget() {
        for (auto it = cache_.begin(); it != cache_.end(); ++it) {
            if (it->second.use_count() == 1) {
                release(*it->second);
                cache_.erase(it);
                break;
            }
        }
        return memoryUsage();
    }
    ResourceBudget::Client budget_{"foliage", [this] { return trimBudget(); }};
    std::array<std::vector<Instance>, 4> visibleLODs_;
    int lodUploads_ = 0, lodJobs_ = 0;
    std::map<std::string, std::string> failures_;
    MaterialTextureCache textures_;
    std::filesystem::path root_;
    unsigned revision_ = ~0u;
    GLuint program_ = 0, instances_ = 0;
    bool attempted_ = false;
    GLint vp_ = -1, model_ = -1, normal_ = -1, dimensions_ = -1, time_ = -1, grass_ = -1,
          tint_ = -1, textured_ = -1;
    GLint bumped_ = -1, strength_ = -1, alpha_ = -1, tiling_ = -1;
    static GLuint shader(GLenum type, const char* source) {
        GLuint s = glCreateShader(type);
        glShaderSource(s, 1, &source, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048]{};
            glGetShaderInfoLog(s, sizeof(log), nullptr, log);
            glDeleteShader(s);
            throw std::runtime_error(log);
        }
        return s;
    }
    static void release(std::vector<Part>& parts) {
        for (auto& p : parts) {
            for (auto& lod : p.lods) {
                if (lod.vbo) {
                    glDeleteBuffers(1, &lod.vbo);
                }
                if (lod.vao) {
                    glDeleteVertexArrays(1, &lod.vao);
                }
            }
            if (p.vbo) {
                glDeleteBuffers(1, &p.vbo);
            }
            if (p.vao) {
                glDeleteVertexArrays(1, &p.vao);
            }
        }
        parts.clear();
    }
    void clear() {
        for (auto& p : cache_) {
            release(*p.second);
        }
        cache_.clear();
        budget_.report({});
        failures_.clear();
        error.clear();
        textures_.clear();
    }
    Part upload(const MeshData& mesh, MaterialProperties material, bool tree = true) {
        Part p;
        p.material = std::move(material);
        if (tree && mesh.vertices.size() >= 72 && mesh.vertices.size() <= 300000) {
            p.lodSource = std::make_shared<MeshData>(mesh);
            p.lodCache =
                (root_.filename() == "Assets" ? root_.parent_path() : root_) / ".cache/tree-lods";
        }

        p.count = GLsizei(mesh.vertices.size());
        for (const auto& v : mesh.vertices) {
            p.radius = std::max(p.radius, std::sqrt(dot(v.position, v.position)));
        }
        glGenVertexArrays(1, &p.vao);
        glGenBuffers(1, &p.vbo);
        glBindVertexArray(p.vao);
        glBindBuffer(GL_ARRAY_BUFFER, p.vbo);
        glBufferData(GL_ARRAY_BUFFER,
                     mesh.vertices.size() * sizeof(Vertex),
                     mesh.vertices.data(),
                     GL_STATIC_DRAW);
        const std::size_t offsets[]{
            offsetof(Vertex, position), offsetof(Vertex, normal), offsetof(Vertex, u)};
        const int sizes[]{3, 3, 2};
        for (int i = 0; i < 3; ++i) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(i,
                                  sizes[i],
                                  GL_FLOAT,
                                  GL_FALSE,
                                  sizeof(Vertex),
                                  reinterpret_cast<void*>(offsets[i]));
        }
        glBindBuffer(GL_ARRAY_BUFFER, instances_);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), nullptr);
        glVertexAttribDivisor(3, 1);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4,
                              1,
                              GL_FLOAT,
                              GL_FALSE,
                              sizeof(Instance),
                              reinterpret_cast<void*>(offsetof(Instance, yaw)));
        glVertexAttribDivisor(4, 1);
        return p;
    }
    void finishLODs(const Part& part) {
        if (part.lodSource && lodJobs_ > 0) {
            const auto source = part.lodSource;
            const auto cache = part.lodCache;
            auto job = WorkerPool::shared().submit(
                [source, cache] { return bakeTreeLODs(*source, cache); });
            if (job) {
                part.lodPending = std::move(*job);
                part.lodSource.reset();
                --lodJobs_;
            }
        }
        try {
            if (part.lodPending.valid() &&
                part.lodPending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                part.lodReady = part.lodPending.get();
            }
            if (part.lodReady && lodUploads_ > 0) {
                for (int i = 2; i >= 0; --i) {
                    auto& mesh = (*part.lodReady)[i];
                    if (mesh.vertices.empty()) {
                        continue;
                    }
                    auto gpu = upload(mesh, part.material, false);
                    part.lods[i] = {gpu.vao, gpu.vbo, gpu.count};
                    mesh.vertices.clear();
                    mesh.vertices.shrink_to_fit();
                    --lodUploads_;
                    break;
                }
                bool any = false;
                for (const auto& mesh : *part.lodReady) {
                    any |= !mesh.vertices.empty();
                }
                if (!any) {
                    part.lodReady.reset();
                }
                budget_.report(memoryUsage());
            }
        } catch (const std::exception& e) {
            part.lodReady.reset();
            error = e.what();
        }
    }
    void load(const AssetManager& assets,
              const std::string& path,
              const std::string& material,
              std::vector<Part>& parts,
              unsigned depth,
              std::size_t& vertices) {
        if (depth > 2 || parts.size() >= 32) {
            throw std::runtime_error("Foliage model exceeds 32 parts");
        }
        const auto docOwner = modelMetadata(assets, path);
        const auto& doc = *docOwner;
        if (doc.at("version") == 2) {
            const auto first = parts.size();
            for (const auto& p : doc.at("parts")) {
                load(assets,
                     p.at("mesh").get<std::string>(),
                     p.value("material", std::string{}),
                     parts,
                     depth + 1,
                     vertices);
            }
            for (std::size_t i = first; i < parts.size(); ++i) {
                parts[i].dependencies.push_back(path);
            }
            return;
        }
        auto mesh = loadModelAsset(assets, path);
        vertices += mesh.vertices.size();
        std::size_t cachedVertices = 0;
        for (const auto& entry : cache_) {
            for (const auto& part : *entry.second) {
                cachedVertices += part.count;
            }
        }
        if (vertices + cachedVertices > 2000000) {
            throw std::runtime_error("Foliage geometry exceeds 2 million cached vertices");
        }
        if (vertices > 300000) {
            throw std::runtime_error("Foliage model exceeds 300000 vertices; use a low-poly tree");
        }
        MaterialProperties m;
        if (!material.empty()) {
            m = loadMaterial(assets, material);
        }
        parts.push_back(upload(mesh, m));
        parts.back().dependencies = {path, material};
    }
    void init() {
        attempted_ = true;
        GLuint v = 0, f = 0;
        try {
            v = shader(GL_VERTEX_SHADER, loadShaderData("foliage.vert").c_str());
            f = shader(GL_FRAGMENT_SHADER, loadShaderData("foliage.frag").c_str());
            program_ = glCreateProgram();
            glAttachShader(program_, v);
            glAttachShader(program_, f);
            glLinkProgram(program_);
            GLint ok = 0;
            glGetProgramiv(program_, GL_LINK_STATUS, &ok);
            if (!ok) {
                throw std::runtime_error("Foliage shader link failed");
            }
            glDeleteShader(v);
            v = 0;
            glDeleteShader(f);
            f = 0;
            glGenBuffers(1, &instances_);
            vp_ = glGetUniformLocation(program_, "vp");
            model_ = glGetUniformLocation(program_, "terrainModel");
            normal_ = glGetUniformLocation(program_, "terrainNormal");
            dimensions_ = glGetUniformLocation(program_, "dimensions");
            time_ = glGetUniformLocation(program_, "time");
            grass_ = glGetUniformLocation(program_, "grass");
            tint_ = glGetUniformLocation(program_, "tint");
            textured_ = glGetUniformLocation(program_, "textured");
            bumped_ = glGetUniformLocation(program_, "bumped");
            strength_ = glGetUniformLocation(program_, "normalStrength");
            alpha_ = glGetUniformLocation(program_, "materialAlpha");
            tiling_ = glGetUniformLocation(program_, "tiling");
        } catch (const std::exception& e) {
            if (v) {
                glDeleteShader(v);
            }
            if (f) {
                glDeleteShader(f);
            }
            if (program_) {
                glDeleteProgram(program_);
            }
            program_ = 0;
            error = e.what();
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Foliage: %s", e.what());
        }
    }
    static float height(const Terrains::Data& d, float x, float z) {
        return Terrains::height(d, x, z);
    }

  public:
    std::string error;
    bool streaming() const {
        return textures_.streaming();
    }
    void shutdown() {
        clear();
        if (instances_) {
            glDeleteBuffers(1, &instances_);
        }
        if (program_) {
            glDeleteProgram(program_);
        }
        instances_ = program_ = 0;
        attempted_ = false;
    }
    void draw(World& world,
              const AssetManager& assets,
              const Mat4& vp,
              Vec3 eye,
              Vec3 skyAmbient = {.12f, .12f, .12f}) {
        if (root_ != assets.root) {
            clear();
            root_ = assets.root;
            revision_ = modelAssetRevision;
        } else if (revision_ != modelAssetRevision) {
            std::vector<std::string> paths;
            if (!AssetChanges::since(revision_, assets.root, paths)) {
                clear();
            } else {
                for (auto it = cache_.begin(); it != cache_.end();) {
                    bool affected = AssetChanges::matches(it->first, paths);
                    for (const auto& part : *it->second) {
                        affected |= AssetChanges::matches(part.material.texture, paths) ||
                                    AssetChanges::matches(part.material.normalMap, paths);
                    }
                    for (const auto& part : *it->second) {
                        for (const auto& dependency : part.dependencies) {
                            affected |= AssetChanges::matches(dependency, paths);
                        }
                    }
                    if (affected) {
                        release(*it->second);
                        it = cache_.erase(it);
                    } else {
                        ++it;
                    }
                }
                textures_.invalidate(paths);
            }
            revision_ = modelAssetRevision;
            budget_.report(memoryUsage());
        }
        lodJobs_ = 1;
        lodUploads_ = 1;
        bool any = false;
        world.eachReadOnly<Terrain>([&](Entity e, const Terrain& t) {
            if (t.data) {
                for (bool trees : {false, true}) {
                    for (const auto& proto : trees ? t.data->treeTypes : t.data->grassTypes) {
                        // Compare without constructing a new key on the hot path.
                        const auto* key = trees ? &proto.asset : nullptr;
                        const char* generated = proto.billboard ? "@billboard" : "@grass";
                        if (proto.asset.empty() ||
                            (trees && AssetManager::extension(proto.asset) == ".prefab") ||
                            (key ? proto.geometryKey != *key : proto.geometryKey != generated)) {
                            proto.geometryLease.reset();
                        }
                        if (!trees) {
                            textures_.retainTexture(proto.textureLease, proto.asset);
                        }
                    }
                }
            }
            any |=
                isActive(world, e) && t.data && (!t.data->grass.empty() || !t.data->trees.empty());
        });
        if (!any) {
            return;
        }
        GLint oldProgram, oldVao, oldBuffer, oldTexture, oldNormalTexture, oldActive;
        glGetIntegerv(GL_CURRENT_PROGRAM, &oldProgram);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &oldVao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &oldBuffer);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActive);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
        glActiveTexture(GL_TEXTURE1);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldNormalTexture);
        glActiveTexture(GL_TEXTURE0);
        bool cull = glIsEnabled(GL_CULL_FACE), blend = glIsEnabled(GL_BLEND),
             depth = glIsEnabled(GL_DEPTH_TEST);
        GLboolean write;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        if (!attempted_) {
            init();
        }
        if (program_) {
            glUseProgram(program_);
            Winds::upload(program_, Winds::active(world));
            glUniform3f(glGetUniformLocation(program_, "skyAmbient"),
                        skyAmbient.x,
                        skyAmbient.y,
                        skyAmbient.z);
            glUniformMatrix4fv(vp_, 1, GL_FALSE, vp.m);
            glUniform1f(time_, float(std::fmod(double(SDL_GetTicksNS()) * 1e-9, 1000.)));
            glUniform1i(glGetUniformLocation(program_, "albedo"), 0);
            glUniform1i(glGetUniformLocation(program_, "normalMap"), 1);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            textures_.beginFrame();
            ViewFrustum frustum(vp);
            world.eachReadOnly<Transform, Terrain>([&](Entity e,
                                                       const Transform& t,
                                                       const Terrain& terrain) {
                if (!isActive(world, e) || !terrain.data ||
                    std::abs(t.scale.x * t.scale.y * t.scale.z) < 1e-8f) {
                    return;
                }
                const auto& d = *terrain.data;
                auto model = transformMatrix(t.position, t.rotation, t.scale);
                glUniformMatrix4fv(model_, 1, GL_FALSE, model.m);
                auto normals = normalMatrix(t.rotation, t.scale);
                glUniformMatrix3fv(normal_, 1, GL_FALSE, normals.m);
                float terrainScale =
                    std::max({std::abs(t.scale.x), std::abs(t.scale.y), std::abs(t.scale.z)});
                for (bool trees : {false, true}) {
                    const auto& types = trees ? d.treeTypes : d.grassTypes;
                    const auto& placed = trees ? d.trees : d.grass;
                    for (int type = 0; type < int(types.size()); ++type) {
                        const auto& proto = types[type];
                        if (proto.asset.empty() ||
                            (trees && AssetManager::extension(proto.asset) == ".prefab")) {
                            proto.geometryLease.reset();
                            proto.textureLease = {};
                            continue;
                        }
                        std::string key =
                            trees ? proto.asset : (proto.billboard ? "@billboard" : "@grass");
                        if (proto.geometryKey != key) {
                            proto.geometryLease.reset();
                            proto.geometryKey = key;
                        }
                        if (failures_.count(key)) {
                            continue;
                        }
                        auto found = cache_.find(key);
                        if (found == cache_.end()) {
                            if (cache_.size() >= 64) {
                                try {
                                    budget_.reclaim();
                                } catch (const ResourceBudget::Deferred&) {
                                    continue;
                                }
                                if (cache_.size() >= 64) {
                                    continue;
                                }
                            }
                            std::vector<Part> parts;
                            try {
                                // Recursive legacy model import is atomic. Charge its
                                // existing worst-case vertex bound before starting it.
                                Streaming::Work streamWork((trees ? std::size_t(2000000) : 12u) *
                                                           sizeof(Vertex));
                                parts.reserve(32);
                                if (trees) {
                                    std::size_t vertices = 0;
                                    load(assets, proto.asset, "", parts, 0, vertices);
                                } else {
                                    MeshData mesh;
                                    for (int plane = 0; plane < (proto.billboard ? 1 : 2);
                                         ++plane) {
                                        Vec3 a = plane ? Vec3{0, 0, -.5f} : Vec3{-.5f, 0, 0},
                                             b = plane ? Vec3{0, 0, .5f} : Vec3{.5f, 0, 0},
                                             c = b + Vec3{0, 1, 0}, dd = a + Vec3{0, 1, 0},
                                             n = plane ? Vec3{1, 0, 0} : Vec3{0, 0, 1};
                                        // MaterialTextureCache flips image rows for GL: base v=0,
                                        // tips v=1.
                                        mesh.vertices.insert(mesh.vertices.end(),
                                                             {{a, n, 0, 0},
                                                              {b, n, 1, 0},
                                                              {c, n, 1, 1},
                                                              {a, n, 0, 0},
                                                              {c, n, 1, 1},
                                                              {dd, n, 0, 1}});
                                    }
                                    parts.push_back(upload(mesh, MaterialProperties{}, false));
                                }
                                auto bundle = std::allocate_shared<Parts>(
                                    LowMemory::TrackedAllocator<Parts, LowMemory::Tag::Meshes>{});
                                bundle->swap(parts);
                                try {
                                    auto target = memoryUsage();
                                    target.cpu += sizeof(Parts) + bundle->capacity() * sizeof(Part);
                                    for (const auto& part : *bundle) {
                                        target.gpu += std::size_t(part.count) * sizeof(Vertex);
                                    }
                                    budget_.admit(target);
                                    found = cache_.emplace(key, bundle).first;
                                } catch (...) {
                                    release(*bundle);
                                    throw;
                                }
                                budget_.report(memoryUsage());
                            } catch (const ResourceBudget::Deferred&) {
                                release(parts);
                                continue; // backpressure is not a permanently broken model
                            } catch (const std::exception& ex) {
                                release(parts);
                                failures_[key] = ex.what();
                                error = ex.what();
                                continue;
                            }
                        }
                        proto.geometryLease = found->second;
                        float radius = 1;
                        for (const auto& part : *found->second) {
                            radius = std::max(radius, part.radius);
                        }
                        radius *= std::max(proto.width, proto.height) * terrainScale;
                        const auto wind = Winds::active(world);
                        radius *= 1 + wind.strength *
                                          (trees ? wind.treeStrength : wind.grassStrength) * 4;
                        for (const auto& part : *found->second) {
                            if (trees) {
                                finishLODs(part);
                            }
                        }
                        for (auto& bucket : visibleLODs_) {
                            bucket.clear();
                        }
                        for (auto p : placed) {
                            if (p.prototype != type) {
                                continue;
                            }
                            Vec3 local{p.x, height(d, p.x, p.z), p.z};
                            Vec3 center = t.position + rotateVector(t.rotation, local * t.scale),
                                 delta = center - eye;
                            float r = radius * p.scale;
                            if (dot(delta, delta) > (proto.distance + r) * (proto.distance + r) ||
                                !frustum.visible(center, r)) {
                                continue;
                            }
                            Transform instance;
                            instance.position = center;
                            if (!RenderVisibility::visible(
                                    world, e, instance, {-r, -r, -r}, {r, r, r})) {
                                continue;
                            }
                            const float relative = std::sqrt(dot(delta, delta)) / std::max(r, .1f);
                            const int level = !trees           ? 0
                                              : relative >= 60 ? 3
                                              : relative >= 25 ? 2
                                              : relative >= 10 ? 1
                                                               : 0;
                            visibleLODs_[level].push_back({local, p.scale, p.yaw});
                        }
                        for (int level = 0; level < 4; ++level) {
                            const auto& visible = visibleLODs_[level];
                            if (visible.empty()) {
                                continue;
                            }
                            glBindBuffer(GL_ARRAY_BUFFER, instances_);
                            glBufferData(GL_ARRAY_BUFFER,
                                         visible.size() * sizeof(Instance),
                                         visible.data(),
                                         GL_STREAM_DRAW);
                            glUniform2f(dimensions_, proto.width, proto.height);
                            glUniform1i(grass_, trees ? 0 : (proto.billboard ? 2 : 1));
                            glUniform3f(glGetUniformLocation(program_, "eye"), eye.x, eye.y, eye.z);
                            for (const auto& part : *found->second) {
                                auto path = trees ? part.material.texture : proto.asset;
                                GLuint texture =
                                    path.empty() ? 0 : textures_.get(assets, path, error);
                                const auto normal = trees && !part.material.normalMap.empty()
                                                        ? textures_.get(assets,
                                                                        part.material.normalMap,
                                                                        error,
                                                                        false,
                                                                        false,
                                                                        false)
                                                        : 0;
                                static const std::string noTexture;
                                if (trees) {
                                    textures_.retainMaterial(part.textureLease,
                                                             path,
                                                             normal ? part.material.normalMap
                                                                    : noTexture,
                                                             noTexture,
                                                             noTexture);
                                } else {
                                    textures_.retainTexture(proto.textureLease, path);
                                }
                                if (!trees && !texture) {
                                    continue;
                                }
                                Vec3 color = proto.color * part.material.color;
                                glUniform3f(tint_, color.x, color.y, color.z);
                                glUniform1i(textured_, texture ? 1 : 0);
                                glUniform1i(bumped_, normal != 0);
                                glUniform1f(strength_, part.material.normalStrength);
                                glUniform1f(alpha_, trees ? part.material.alpha : 1.f);
                                glUniform2f(tiling_, part.material.tilingX, part.material.tilingY);
                                glActiveTexture(GL_TEXTURE1);
                                glBindTexture(GL_TEXTURE_2D, normal);
                                glActiveTexture(GL_TEXTURE0);
                                glBindTexture(GL_TEXTURE_2D, texture);
                                GLuint vao = part.vao;
                                GLsizei count = part.count;
                                if (trees) {
                                    for (int lod = level - 1; lod >= 0; --lod) {
                                        if (part.lods[lod].vao) {
                                            vao = part.lods[lod].vao;
                                            count = part.lods[lod].count;
                                            break;
                                        }
                                    }
                                }
                                glBindVertexArray(vao);
                                glStencilFunc(GL_ALWAYS, LayerSettings::effective(world, e), 0xff);
                                glDrawArraysInstanced(
                                    GL_TRIANGLES, 0, count, GLsizei(visible.size()));
                            }
                        }
                    }
                }
            });
        }
        glDepthMask(write);
        if (cull) {
            glEnable(GL_CULL_FACE);
        } else {
            glDisable(GL_CULL_FACE);
        }
        if (blend) {
            glEnable(GL_BLEND);
        } else {
            glDisable(GL_BLEND);
        }
        if (!depth) {
            glDisable(GL_DEPTH_TEST);
        }
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, oldNormalTexture);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, oldTexture);
        glActiveTexture(oldActive);
        glUseProgram(oldProgram);
        glBindVertexArray(oldVao);
        glBindBuffer(GL_ARRAY_BUFFER, oldBuffer);
    }
};
