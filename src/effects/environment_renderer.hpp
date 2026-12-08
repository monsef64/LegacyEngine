#pragma once
#include "core/fixed_draw_buffer.hpp"
#include "core/frustum.hpp"
#include "core/hierarchy.hpp"
#include "effects/water_mesh.hpp"
#include "rendering/shader_data.hpp"
#include "scene/scene_camera.hpp"
#include <SDL3/SDL.h>
#include <glad/gl.h>
#include <map>
#include <tuple>

// Transparent environment pass; screen-space water snapshots the current scene once per view.
class EnvironmentRenderer {
    struct Vertex {
        Vec3 p;
        float u, v;
        Vec3 normal{0, 1, 0};
    };
    struct Mesh {
        GLuint vao = 0, vbo = 0;
        GLsizei count = 0;
        std::string signature;
    };
    std::map<std::tuple<unsigned, unsigned, int>, Mesh> meshes_;
    GLuint program_ = 0;
    GLuint sceneFbo_ = 0, sceneColor_ = 0, sceneDepth_ = 0;
    int sceneWidth_ = 0, sceneHeight_ = 0;
    std::map<std::string, GLint, std::less<>> locations_;
    std::string signatureScratch_;
    bool attempted_ = false;
    Uint64 nextShaderCheck_ = 0;
    std::filesystem::file_time_type vertexStamp_{}, fragmentStamp_{};
    void ensureProgram() {
        const auto now = SDL_GetTicks();
        if (attempted_ && now < nextShaderCheck_) {
            return;
        }
        nextShaderCheck_ = now + 1000;
        std::error_code ec;
        const auto vertex =
            std::filesystem::last_write_time(shaderDataPath("environment.vert"), ec);
        ec.clear();
        const auto fragment =
            std::filesystem::last_write_time(shaderDataPath("environment.frag"), ec);
        if (!attempted_) {
            vertexStamp_ = vertex;
            fragmentStamp_ = fragment;
            init();
            return;
        }
        if (vertex == vertexStamp_ && fragment == fragmentStamp_) {
            return;
        }
        vertexStamp_ = vertex;
        fragmentStamp_ = fragment;
        const auto old = program_;
        program_ = 0;
        init();
        if (program_) {
            if (old) {
                glDeleteProgram(old);
            }
            locations_.clear();
        } else {
            program_ = old; // Keep the last working program on invalid source edits.
        }
    }
    std::string error;
    static GLuint compile(GLenum type, const char* source) {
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
    void init() {
        attempted_ = true;
        GLuint v = 0, f = 0;
        try {
            v = compile(GL_VERTEX_SHADER, loadShaderData("environment.vert").c_str());
            f = compile(GL_FRAGMENT_SHADER, loadShaderData("environment.frag").c_str());
            program_ = glCreateProgram();
            glAttachShader(program_, v);
            glAttachShader(program_, f);
            glLinkProgram(program_);
            GLint ok = 0;
            glGetProgramiv(program_, GL_LINK_STATUS, &ok);
            if (!ok) {
                throw std::runtime_error("Environment shader link failed");
            }
            glDeleteShader(v);
            glDeleteShader(f);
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
            SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Cloud/River renderer: %s", e.what());
        }
    }
    static void release(Mesh& m) {
        if (m.vbo) {
            glDeleteBuffers(1, &m.vbo);
        }
        if (m.vao) {
            glDeleteVertexArrays(1, &m.vao);
        }
        m = {};
    }
    static void quad(std::vector<Vertex>& v, Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
        v.insert(v.end(), {{a, 0, 0}, {b, 0, 1}, {c, 1, 1}, {a, 0, 0}, {c, 1, 1}, {d, 1, 0}});
    }
    static std::vector<Vertex> geometry(const CloudSystem& c) {
        std::vector<Vertex> v;
        if (!c.volumetric) {
            quad(v, {-.5f, 0, -.5f}, {-.5f, 0, .5f}, {.5f, 0, .5f}, {.5f, 0, -.5f});
            return v;
        }
        const Vec3 a{-.5f, -.5f, -.5f}, b{.5f, -.5f, -.5f}, c1{.5f, .5f, -.5f}, d{-.5f, .5f, -.5f},
            e{-.5f, -.5f, .5f}, f{.5f, -.5f, .5f}, g{.5f, .5f, .5f}, h{-.5f, .5f, .5f};
        quad(v, b, a, d, c1);
        quad(v, e, f, g, h);
        quad(v, a, e, h, d);
        quad(v, f, b, c1, g);
        quad(v, d, h, g, c1);
        quad(v, a, b, f, e);
        return v;
    }
    static std::vector<Vertex> geometry(const River& r) {
        std::vector<Vertex> v;
        int n = (int(r.points.size()) - 1) * r.subdivisions;
        v.reserve(n * 6);
        Vec3 lastL{}, lastR{}, lastNormal{0, 1, 0};
        float distance = 0;
        for (int i = 0; i <= n; ++i) {
            float t = float(i) / n;
            Vec3 p = Environment::curve(r, t);
            Vec3 tangent = Environment::curve(r, std::min(1.f, t + .001f)) -
                           Environment::curve(r, std::max(0.f, t - .001f));
            Vec3 side = normalize(Vec3{-tangent.z, 0, tangent.x});
            if (dot(side, side) < .1f) {
                side = {1, 0, 0};
            }
            Vec3 normal = normalize(cross(side, tangent));
            if (dot(normal, normal) < .1f) {
                normal = {0, 1, 0};
            }
            if (normal.y < 0) {
                normal = normal * -1.f;
            }
            Vec3 l = p - side * (r.width * .5f), rr = p + side * (r.width * .5f);
            if (i) {
                float next = distance + std::sqrt(dot(l - lastL, l - lastL));
                v.insert(v.end(),
                         {{lastL, 0, distance, lastNormal},
                          {l, 0, next, normal},
                          {rr, 1, next, normal},
                          {lastL, 0, distance, lastNormal},
                          {rr, 1, next, normal},
                          {lastR, 1, distance, lastNormal}});
                distance = next;
            }
            lastL = l;
            lastR = rr;
            lastNormal = normal;
        }
        for (int pass = 0; pass < 3 && v.size() * 4 < 120000; ++pass) {
            std::vector<Vertex> refined;
            for (size_t i = 0; i + 2 < v.size(); i += 3) {
                auto a = v[i], b = v[i + 1], c = v[i + 2];
                auto mid = [](Vertex x, Vertex y) {
                    return Vertex{(x.p + y.p) * .5f,
                                  (x.u + y.u) * .5f,
                                  (x.v + y.v) * .5f,
                                  normalize(x.normal + y.normal)};
                };
                auto ab = mid(a, b), bc = mid(b, c), ca = mid(c, a);
                refined.insert(refined.end(), {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
            }
            v = std::move(refined);
        }
        return v;
    }

    struct Contact {
        float x, y, z, radius;
    };
    using Contacts = FixedDrawBuffer<Contact, 16>;
    struct Segment {
        Vec3 a, b, side;
    };
    std::vector<Segment> segmentScratch_;
    static Contacts
    meshContacts(World& world, Entity e, const Transform& t, const AssetManager& assets) {
        Contacts contacts;
        try {
            const auto& mesh = Waters::geometry(world, e, assets, false);
            unsigned considered = 0;
            float bound = 0;
            for (const auto& vertex : mesh.vertices) {
                auto p = vertex.position * t.scale;
                bound = std::max(bound, std::sqrt(dot(p, p)));
            }
            auto point = [&](Vec3 p) { return t.position + rotateVector(t.rotation, p * t.scale); };
            world.eachReadOnly<Transform, Collider>(
                [&](Entity other, const Transform& p, const Collider& c) {
                    if (contacts.size() >= 16 || considered >= 128 || e == other || c.isTrigger ||
                        !isActive(world, other) || c.shape == ColliderShape::Mesh) {
                        return;
                    }
                    ++considered;
                    auto center = p.position + rotateVector(p.rotation, c.center * p.scale);
                    auto size = c.size * p.scale;
                    float radius = c.shape == ColliderShape::Box
                                       ? .5f * std::sqrt(dot(size, size))
                                       : c.radius * std::max({std::abs(p.scale.x),
                                                              std::abs(p.scale.y),
                                                              std::abs(p.scale.z)});
                    auto delta = center - t.position;
                    if (dot(delta, delta) > (bound + radius) * (bound + radius)) {
                        return;
                    }
                    for (size_t i = 0; i + 2 < mesh.vertices.size(); i += 3) {
                        Vec3 hit, normal;
                        if (Waters::surface(point(mesh.vertices[i].position),
                                            point(mesh.vertices[i + 1].position),
                                            point(mesh.vertices[i + 2].position),
                                            center,
                                            hit,
                                            normal)) {
                            hit.y += Environment::waterWave(
                                hit, world.get<Water>(e), Environment::waterTime);
                            if (std::abs(dot(center - hit, normal)) > radius) {
                                continue;
                            }
                            contacts.push_back({hit.x, hit.y, hit.z, std::max(.05f, radius * .6f)});
                            break;
                        }
                    }
                });
        } catch (const std::exception&) {
        }
        return contacts;
    }
    // Visual surface intersections, not rigid-body forces. Bounds are deliberately
    // conservative for round colliders; triggers and mesh colliders are excluded.
    Contacts
    riverContacts(World& world, Entity riverEntity, const Transform& pose, const River& river) {
        Contacts result;
        auto& segments = segmentScratch_;
        segments.clear();
        auto worldPoint = [&](Vec3 p) {
            return pose.position + rotateVector(pose.rotation, p * pose.scale);
        };
        const int samples = (int(river.points.size()) - 1) * river.subdivisions;
        segments.reserve(std::size_t(samples));
        for (int i = 0; i < samples; ++i) {
            const auto a = Environment::curve(river, float(i) / samples);
            const auto b = Environment::curve(river, float(i + 1) / samples);
            auto side = normalize(Vec3{-(b - a).z, 0, (b - a).x});
            if (dot(side, side) < .1f) {
                side = {1, 0, 0};
            }
            segments.push_back(
                {worldPoint(a),
                 worldPoint(b),
                 rotateVector(pose.rotation, side * pose.scale) * (river.width * .5f)});
        }
        unsigned considered = 0;
        world.eachReadOnly<Transform, Collider>(
            [&](Entity e, const Transform& t, const Collider& c) {
                if (e == riverEntity || result.size() >= 16 || considered >= 512 ||
                    !isActive(world, e) || c.isTrigger || c.shape == ColliderShape::Mesh) {
                    return;
                }
                ++considered;
                Vec3 half;
                if (c.shape == ColliderShape::Box) {
                    auto size = c.size * t.scale;
                    half = {std::abs(size.x) * .5f, std::abs(size.y) * .5f, std::abs(size.z) * .5f};
                } else {
                    const float radius =
                        std::abs(c.radius) *
                        std::max({std::abs(t.scale.x), std::abs(t.scale.y), std::abs(t.scale.z)});
                    half = {radius,
                            radius + (c.shape == ColliderShape::Capsule
                                          ? std::abs(c.height * t.scale.y) * .5f
                                          : 0),
                            radius};
                    if (c.shape == ColliderShape::Cone) {
                        half.y = std::abs(c.height * t.scale.y) * .5f;
                    }
                }
                const auto center = t.position + rotateVector(t.rotation, c.center * t.scale);
                if (!Environment::finite(center) || !Environment::finite(half)) {
                    return;
                }
                const auto ax = rotateVector(t.rotation, {1, 0, 0}),
                           ay = rotateVector(t.rotation, {0, 1, 0}),
                           az = rotateVector(t.rotation, {0, 0, 1});
                auto extent = [&](Vec3 direction) {
                    return std::abs(dot(direction, ax)) * half.x +
                           std::abs(dot(direction, ay)) * half.y +
                           std::abs(dot(direction, az)) * half.z;
                };
                float best = 1e30f;
                Vec3 contact{};
                float contactRadius = 0;
                for (const auto& segment : segments) {
                    const auto delta = segment.b - segment.a;
                    const float len2 = dot(delta, delta);
                    if (len2 < 1e-10f) {
                        continue;
                    }
                    const auto along = normalize(delta), across = normalize(segment.side);
                    const auto normal = normalize(cross(along, across));
                    if (dot(normal, normal) < .1f) {
                        continue;
                    }
                    const float u = std::clamp(dot(center - segment.a, delta) / len2, 0.f, 1.f);
                    const auto nearest = segment.a + delta * u;
                    const auto offset = center - nearest;
                    const float width = std::sqrt(dot(segment.side, segment.side));
                    if (std::abs(dot(offset, normal)) > extent(normal) + .03f ||
                        std::abs(dot(offset, across)) > width + extent(across) ||
                        std::abs(dot(offset, along)) > extent(along) + .03f) {
                        continue;
                    }
                    const float score = dot(offset, offset);
                    if (score < best) {
                        best = score;
                        contact = center - normal * dot(offset, normal);
                        contactRadius =
                            std::clamp(std::min(extent(along), extent(across)), .05f, 20.f);
                    }
                }
                if (best < 1e29f) {
                    result.push_back({contact.x, contact.y, contact.z, contactRadius});
                }
            });
        return result;
    }

  public:
    void shutdown() {
        if (sceneFbo_) {
            glDeleteFramebuffers(1, &sceneFbo_);
        }
        if (sceneColor_) {
            glDeleteTextures(1, &sceneColor_);
        }
        if (sceneDepth_) {
            glDeleteTextures(1, &sceneDepth_);
        }
        sceneFbo_ = sceneColor_ = sceneDepth_ = 0;
        sceneWidth_ = sceneHeight_ = 0;
        for (auto& kv : meshes_) {
            release(kv.second);
        }
        meshes_.clear();
        std::vector<Segment>{}.swap(segmentScratch_);
        locations_.clear();
        std::string{}.swap(signatureScratch_);
        if (program_) {
            glDeleteProgram(program_);
        }
        program_ = 0;
        attempted_ = false;
        nextShaderCheck_ = 0;
    }
    void draw(World& world, const AssetManager& assets, const Mat4& vp, Vec3 eye) {
        struct Item {
            Entity e;
            int kind;
            float distance;
        };
        FixedDrawBuffer<Item, 256> items;
        const ViewFrustum frustum(vp);
        auto collect = [&](Entity e, const Transform& t, int kind, float radius) {
            if (items.size() >= 256 || !isActive(world, e) ||
                !frustum.visible(t.position, radius)) {
                return;
            }
            Vec3 d = t.position - eye;
            items.push_back({e, kind, dot(d, d)});
        };
        world.eachReadOnly<Transform, CloudSystem>(
            [&](Entity e, const Transform& t, const CloudSystem& c) {
                if (c.enabled && Environment::valid(c) && c.opacity > 0 && c.coverage > 0 &&
                    c.density > 0) {
                    Vec3 size = t.scale * c.size;
                    collect(e, t, 1, std::sqrt(dot(size, size)) * .5f);
                }
            });
        world.eachReadOnly<Transform, River>([&](Entity e, const Transform& t, const River& r) {
            if (r.enabled && Environment::valid(r) && r.opacity > 0) {
                float radius = 0;
                for (auto p : r.points) {
                    radius = std::max(radius, std::sqrt(dot(p, p)));
                }
                float scale =
                    std::max({std::abs(t.scale.x), std::abs(t.scale.y), std::abs(t.scale.z)});
                collect(e, t, 0, (radius * 1.5f + r.width) * scale + r.waveHeight);
            }
        });
        world.eachReadOnly<Transform, Water>([&](Entity e, const Transform& t, const Water& w) {
            if (!w.enabled || !Environment::valid(w) || w.opacity <= 0) {
                return;
            }
            try {
                float radius = 0;
                for (const auto& v : Waters::geometry(world, e, assets).vertices) {
                    radius = std::max(radius,
                                      std::sqrt(dot(v.position * t.scale, v.position * t.scale)));
                }
                collect(e, t, 2, radius + w.waveHeight);
            } catch (const std::exception& ex) {
                error = ex.what();
            }
        });
        for (auto it = meshes_.begin(); it != meshes_.end();) {
            Entity e{std::get<0>(it->first), std::get<1>(it->first)};
            if (!world.alive(e) || (std::get<2>(it->first) == 0   ? !world.has<River>(e)
                                    : std::get<2>(it->first) == 2 ? !world.has<Water>(e)
                                                                  : !world.has<CloudSystem>(e))) {
                release(it->second);
                it = meshes_.erase(it);
            } else {
                ++it;
            }
        }
        if (items.empty()) {
            return;
        }
        try {
            ensureProgram();
        } catch (const std::exception& ex) {
            error = ex.what();
        }

        if (!program_) {
            return;
        }
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
            return a.distance > b.distance;
        });
        GLint oldProgram, oldVao, oldBuffer, src, dst, srcA, dstA, frontFace;
        glGetIntegerv(GL_FRONT_FACE, &frontFace);
        glGetIntegerv(GL_CURRENT_PROGRAM, &oldProgram);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &oldVao);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &oldBuffer);
        glGetIntegerv(GL_BLEND_SRC_RGB, &src);
        glGetIntegerv(GL_BLEND_DST_RGB, &dst);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcA);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &dstA);
        bool blend = glIsEnabled(GL_BLEND), depth = glIsEnabled(GL_DEPTH_TEST),
             cull = glIsEnabled(GL_CULL_FACE);
        GLboolean write;
        glGetBooleanv(GL_DEPTH_WRITEMASK, &write);
        GLint viewport[4], oldActive, oldTextures[2];
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &oldActive);
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTextures[i]);
        }
        bool screenWater = false;
        for (const auto& item : items) {
            if (item.kind != 1) {
                const River& river = item.kind == 2
                                         ? static_cast<const River&>(world.get<Water>(item.e))
                                         : world.get<River>(item.e);
                screenWater |= river.shaderStyle == 8;
            }
        }
        if (screenWater && viewport[2] > 0 && viewport[3] > 0) {
            GLint readFbo, drawFbo;
            glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
            if (!sceneFbo_) {
                glGenFramebuffers(1, &sceneFbo_);
            }
            if (!sceneColor_) {
                glGenTextures(1, &sceneColor_);
            }
            if (!sceneDepth_) {
                glGenTextures(1, &sceneDepth_);
            }
            if (sceneWidth_ != viewport[2] || sceneHeight_ != viewport[3]) {
                sceneWidth_ = viewport[2];
                sceneHeight_ = viewport[3];
                for (int i = 0; i < 2; ++i) {
                    glActiveTexture(GL_TEXTURE0 + i);
                    glBindTexture(GL_TEXTURE_2D, i ? sceneDepth_ : sceneColor_);
                    glTexImage2D(GL_TEXTURE_2D,
                                 0,
                                 i ? GL_DEPTH24_STENCIL8 : GL_RGBA16F,
                                 sceneWidth_,
                                 sceneHeight_,
                                 0,
                                 i ? GL_DEPTH_STENCIL : GL_RGBA,
                                 i ? GL_UNSIGNED_INT_24_8 : GL_FLOAT,
                                 nullptr);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                }
            }
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, sceneFbo_);
            glFramebufferTexture2D(
                GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColor_, 0);
            glFramebufferTexture2D(
                GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sceneDepth_, 0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
                // Read the view currently being drawn, not a caller's unrelated read target.
                glBindFramebuffer(GL_READ_FRAMEBUFFER, drawFbo);
                const bool scissor = glIsEnabled(GL_SCISSOR_TEST);
                glDisable(GL_SCISSOR_TEST);
                glBlitFramebuffer(viewport[0],
                                  viewport[1],
                                  viewport[0] + sceneWidth_,
                                  viewport[1] + sceneHeight_,
                                  0,
                                  0,
                                  sceneWidth_,
                                  sceneHeight_,
                                  GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT,
                                  GL_NEAREST);
                if (scissor) {
                    glEnable(GL_SCISSOR_TEST);
                }
            } else {
                screenWater = false;
            }
            glBindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
        }
        glUseProgram(program_);
        glFrontFace(GL_CCW);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_FALSE);
        auto loc = [&](const char* n) {
            const auto found = locations_.find(n);
            if (found != locations_.end()) {
                return found->second;
            }
            const auto location = glGetUniformLocation(program_, n);
            locations_.emplace(n, location);
            return location;
        };
        auto scalar = [&](const char* n, float v) { glUniform1f(loc(n), v); };
        const auto invVP = inverseCameraMatrix(vp);
        glUniformMatrix4fv(loc("inverseVP"), 1, GL_FALSE, invVP.m);
        glUniform4f(loc("viewport"),
                    float(viewport[0]),
                    float(viewport[1]),
                    float(viewport[2]),
                    float(viewport[3]));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, sceneColor_);
        glUniform1i(loc("sceneColor"), 0);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, sceneDepth_);
        glUniform1i(loc("sceneDepth"), 1);
        glUniformMatrix4fv(loc("vp"), 1, GL_FALSE, vp.m);
        glUniform3f(loc("eye"), eye.x, eye.y, eye.z);
        scalar("time", float(std::fmod(double(SDL_GetTicksNS()) * 1e-9, 10000.)));
        for (const auto& item : items) {
            const auto& t = world.get<Transform>(item.e);
            Vec3 scale = t.scale, tint;
            auto& signature = signatureScratch_;
            signature.clear();
            int mode = 0;
            const CloudSystem* cloud = nullptr;
            const River* river = nullptr;
            if (item.kind == 1) {
                scalar("time", float(std::fmod(double(SDL_GetTicksNS()) * 1e-9, 10000.)));
                cloud = &world.get<CloudSystem>(item.e);
                scale = scale * cloud->size;
                tint = cloud->color;
                mode = cloud->volumetric ? 2 : 1;
                signature = cloud->volumetric ? "cube" : "plane";
                scalar("coverage", cloud->coverage);
                scalar("density", cloud->density);
                scalar("noiseScale", cloud->scale);
                scalar("speed", cloud->speed);
                scalar("opacity", cloud->opacity);
                glUniform1i(loc("steps"), cloud->steps);
            } else {
                scalar("time", float(Environment::waterTime));
                river = item.kind == 2 ? static_cast<const River*>(&world.get<Water>(item.e))
                                       : &world.get<River>(item.e);
                tint = river->color;
                auto keyValue = [&](auto value) {
                    signature.append(reinterpret_cast<const char*>(&value), sizeof(value));
                };
                keyValue(river->width);
                keyValue(river->subdivisions);
                for (auto p : river->points) {
                    keyValue(p.x);
                    keyValue(p.y);
                    keyValue(p.z);
                }
                if (item.kind == 2) {
                    const auto& w = world.get<Water>(item.e);
                    signature += w.mesh;
                    const auto* r = world.tryGet<MeshRenderer>(item.e);
                    if (r) {
                        signature += r->model;
                        keyValue(r->mesh.id);
                    }
                    keyValue(modelAssetRevision);
                }
                scalar("waveHeight", river->waveHeight);
                scalar("waveLength", river->waveLength);
                scalar("waveSpeed", river->waveSpeed);
                glUniform1i(loc("waterStyle"),
                            river->shaderStyle == 8 && !screenWater ? 0 : river->shaderStyle);
                glUniform1i(loc("refractionMode"), river->refractionMode);
                glUniform1i(loc("reflectionMode"), river->reflectionMode);
                glUniform1i(loc("traceSteps"), river->traceSteps);
                scalar("waterIOR", river->waterIOR);
                scalar("absorption", river->absorption);
                scalar("traceDistance", river->traceDistance);
                scalar("edgeFade", river->edgeFade);
                glUniform1i(loc("meshWater"), item.kind == 2 ? 1 : 0);
                scalar("speed", river->flowing ? river->speed * river->flowAmount : 0);
                glUniform1i(loc("transparentWater"), river->transparent ? 1 : 0);
                scalar("contactStrength", river->collisionStrength);
                const auto contacts =
                    river->collisionEffects && river->collisionStrength > 0
                        ? (item.kind == 2 ? meshContacts(world, item.e, t, assets)
                                          : riverContacts(world, item.e, t, *river))
                        : Contacts{};
                glUniform1i(loc("contactCount"), int(contacts.size()));
                if (!contacts.empty()) {
                    glUniform4fv(loc("contacts[0]"), GLsizei(contacts.size()), &contacts[0].x);
                }
                scalar("opacity", river->opacity);
                scalar("waveScale", river->waveScale);
                scalar("waveStrength", river->waveStrength);
                scalar("foam", river->foam);
            }
            if (std::abs(scale.x * scale.y * scale.z) < 1e-8f || !Environment::finite(scale)) {
                continue;
            }
            auto key = std::make_tuple(item.e.index, item.e.generation, item.kind);
            if (!meshes_.count(key) && meshes_.size() >= 256) {
                continue;
            }
            auto& mesh = meshes_[key];
            if (mesh.signature != signature) {
                auto vertices = cloud ? geometry(*cloud) : geometry(*river);
                if (item.kind == 2) {
                    vertices.clear();
                    try {
                        for (const auto& v : Waters::geometry(world, item.e, assets).vertices) {
                            vertices.push_back({v.position, v.u, v.v, v.normal});
                        }
                    } catch (const std::exception& ex) {
                        error = ex.what();
                        continue;
                    }
                }
                if (!mesh.vao) {
                    glGenVertexArrays(1, &mesh.vao);
                    glGenBuffers(1, &mesh.vbo);
                }
                glBindVertexArray(mesh.vao);
                glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
                glBufferData(GL_ARRAY_BUFFER,
                             vertices.size() * sizeof(Vertex),
                             vertices.data(),
                             GL_STATIC_DRAW);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1,
                                      2,
                                      GL_FLOAT,
                                      GL_FALSE,
                                      sizeof(Vertex),
                                      reinterpret_cast<void*>(offsetof(Vertex, u)));
                glEnableVertexAttribArray(2);
                glVertexAttribPointer(2,
                                      3,
                                      GL_FLOAT,
                                      GL_FALSE,
                                      sizeof(Vertex),
                                      reinterpret_cast<void*>(offsetof(Vertex, normal)));
                mesh.count = GLsizei(vertices.size());
                mesh.signature = signature;
            }
            auto model = transformMatrix(t.position, t.rotation, scale),
                 inv = inverseCameraMatrix(model);
            glUniformMatrix4fv(loc("model"), 1, GL_FALSE, model.m);
            glUniformMatrix4fv(loc("inverseModel"), 1, GL_FALSE, inv.m);
            glUniform3f(loc("tint"), tint.x, tint.y, tint.z);
            scalar("handedness", scale.x * scale.y * scale.z > 0 ? 1.f : -1.f);
            glUniform1i(loc("mode"), mode);
            glBindVertexArray(mesh.vao);
            glDrawArrays(GL_TRIANGLES, 0, mesh.count);
        }
        for (int i = 0; i < 2; ++i) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(GL_TEXTURE_2D, oldTextures[i]);
        }
        glActiveTexture(oldActive);
        glDepthMask(write);
        glFrontFace(frontFace);
        if (!blend) {
            glDisable(GL_BLEND);
        }
        if (!depth) {
            glDisable(GL_DEPTH_TEST);
        }
        if (cull) {
            glEnable(GL_CULL_FACE);
        }
        glBlendFuncSeparate(src, dst, srcA, dstA);
        glUseProgram(oldProgram);
        glBindVertexArray(oldVao);
        glBindBuffer(GL_ARRAY_BUFFER, oldBuffer);
    }
};
