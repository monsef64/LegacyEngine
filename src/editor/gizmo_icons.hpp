#pragma once
#include "../../third_party/stb/stb_image.h"
#include "core/hierarchy.hpp"
#include "editor/editor_layout.hpp"
#include "rendering/shader_data.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <glad/gl.h>
#include <imgui.h>
#include <map>
#include <memory>
#include <set>
#include <vector>

// Fixed editor artwork, not asset thumbnails. No project source is decoded here.
class GizmoIcons {
    enum Kind {
        Particles,
        Audio,
        TerrainIcon,
        TimerIcon,
        AnimatorIcon,
        AnimationIcon,
        CameraIcon,
        Body,
        Navigation,
        Obstacle,
        LaserIcon,
        Point,
        Spot,
        Sun,
        VehicleIcon,
        Ray,
        Count,
        None = Count
    };
    inline static constexpr const char* files_[Count]{"particles",
                                                      "audio",
                                                      "terrain",
                                                      "timer",
                                                      "animator",
                                                      "animation",
                                                      "camera",
                                                      "rigidbody",
                                                      "navmesh",
                                                      "navmesh-obstacle",
                                                      "laser",
                                                      "point-light",
                                                      "spotlight",
                                                      "directional-light",
                                                      "vehicle",
                                                      "raycast"};
    std::array<GLuint, Count> textures_{};
    std::array<bool, Count> attempted_{};
    struct Node {
        Entity entity{};
        Kind kind = None;
        std::vector<std::size_t> children;
        std::size_t source = SIZE_MAX;
        unsigned char state = 0;
    };
    struct Icon {
        Entity owner{}, source{};
        Kind kind = None;
    };
    std::vector<Icon> icons_;
    World* world_ = nullptr;
    int frame_ = -1;
    static std::uint64_t key(Entity e) {
        return (std::uint64_t(e.generation) << 32) | e.index;
    }
    static Kind component(World& world, Entity e, int id) {
        switch (id) {
        case 1:
            return world.has<RigidBody>(e) ? Body : None;
        case 6:
            return world.has<Camera>(e) ? CameraIcon : None;
        case 7:
            return world.has<AudioSource>(e) ? Audio : None;
        case 8:
            return world.has<AudioListener>(e) ? Audio : None;
        case 9:
            return world.has<DirectionalLight>(e) ? Sun : None;
        case 10:
            return world.has<PointLight>(e) ? Point : None;
        case 11:
            return world.has<SpotLight>(e) ? Spot : None;
        case 15:
            return world.has<Raycast>(e) ? Ray : None;
        case 16:
            return world.has<Animation>(e) ? AnimationIcon : None;
        case 17:
            return world.has<ParticleSystem>(e) ? Particles : None;
        case 18:
            return world.has<Laser>(e) ? LaserIcon : None;
        case 20:
            return world.has<Terrain>(e) ? TerrainIcon : None;
        case 25:
            return world.has<Vehicle>(e) ? VehicleIcon : None;
        case 29:
            return world.has<NavMeshAgent>(e) ? Navigation : None;
        case 30:
            return world.has<NavMeshObstacle>(e) ? Obstacle : None;
        case 31:
            return world.has<Animator>(e) ? AnimatorIcon : None;
        case 35:
            return world.has<Timer>(e) ? TimerIcon : None;
        default:
            return None;
        }
    }
    static Kind own(World& world, Entity e) {
        if (!world.has<Transform>(e)) {
            return None;
        }
        if (const auto* order = world.tryGet<InspectorOrder>(e)) {
            for (int id : order->types) {
                auto kind = component(world, e, id);
                if (kind != None) {
                    return kind;
                }
            }
        }
        // The Inspector appends any component omitted from an authored order.
        for (int id : {1, 6, 9, 10, 11, 8, 7, 15, 16, 17, 18, 20, 25, 29, 30, 31, 35}) {
            auto kind = component(world, e, id);
            if (kind != None) {
                return kind;
            }
        }
        return None;
    }
    GLuint texture(Kind kind) {
        if (attempted_[kind]) {
            return textures_[kind];
        }
        attempted_[kind] = true;
        // The unselected Particles design deliberately uses the vector fallback.
        if (kind == Particles) {
            return 0;
        }
        try {
            const char* base = SDL_GetBasePath();
            const auto root = engineDataRoot.empty()
                                  ? std::filesystem::path(base ? base : ".") / "data"
                                  : engineDataRoot;
            const auto path = root / "editor/gizmos" / (std::string(files_[kind]) + ".png");
            const auto bytes = std::filesystem::file_size(path);
            if (!bytes || bytes > 4 * 1024 * 1024) {
                throw std::runtime_error("Invalid gizmo image size");
            }
            std::vector<unsigned char> data(static_cast<std::size_t>(bytes));
            std::ifstream input(path, std::ios::binary);
            input.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
            int w = 0, h = 0, channels = 0;
            if (!input ||
                !stbi_info_from_memory(data.data(), int(data.size()), &w, &h, &channels) ||
                w <= 0 || h <= 0 || w > 512 || h > 512) {
                throw std::runtime_error("Invalid gizmo image dimensions");
            }
            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
                stbi_load_from_memory(data.data(), int(data.size()), &w, &h, &channels, 4),
                stbi_image_free);
            if (!pixels) {
                throw std::runtime_error("Cannot decode gizmo image");
            }
            GLint active, binding, pbo, alignment, row, rows, columns;
            glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
            glActiveTexture(GL_TEXTURE0);
            glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
            glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
            glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
            glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
            glGetIntegerv(GL_UNPACK_SKIP_ROWS, &rows);
            glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &columns);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
            glGenTextures(1, &textures_[kind]);
            glBindTexture(GL_TEXTURE_2D, textures_[kind]);
            glTexImage2D(
                GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.get());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, GLuint(binding));
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(pbo));
            glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, rows);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, columns);
            glActiveTexture(GLenum(active));
        } catch (const std::exception& error) {
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Gizmo %s: %s", files_[kind], error.what());
        }
        return textures_[kind];
    }
    void prepare(World& world) {
        if (world_ == &world && frame_ == ImGui::GetFrameCount()) {
            return;
        }
        world_ = &world;
        frame_ = ImGui::GetFrameCount();
        icons_.clear();
        std::vector<Node> nodes;
        std::map<std::uint64_t, std::size_t> index;
        for (auto e : world.entities()) {
            if (world.has<TerrainTreeMember>(e)) {
                continue;
            }
            index.emplace(key(e), nodes.size());
            Node node;
            node.entity = e;
            node.kind = own(world, e);
            nodes.push_back(std::move(node));
        }
        std::vector<std::size_t> roots;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            auto parent = index.find(key(getParent(world, nodes[i].entity)));
            if (parent == index.end() || parent->second == i) {
                roots.push_back(i);
            } else {
                nodes[parent->second].children.push_back(i);
            }
        }
        std::vector<std::size_t> preorder;
        std::vector<std::pair<std::size_t, bool>> stack;
        auto walk = [&](std::size_t root) {
            stack.push_back({root, false});
            while (!stack.empty()) {
                const auto [i, exit] = stack.back();
                stack.pop_back();
                auto& node = nodes[i];
                if (exit) {
                    node.source = node.kind != None ? i : SIZE_MAX;
                    if (node.source == SIZE_MAX) {
                        for (auto child : node.children) {
                            if (nodes[child].state == 2 && nodes[child].source != SIZE_MAX) {
                                node.source = nodes[child].source;
                                break;
                            }
                        }
                    }
                    node.state = 2;
                    continue;
                }
                if (node.state) {
                    continue;
                }
                node.state = 1;
                preorder.push_back(i);
                stack.push_back({i, true});
                for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
                    if (!nodes[*it].state) {
                        stack.push_back({*it, false});
                    }
                }
            }
        };
        for (auto root : roots) {
            if (!nodes[root].state) {
                walk(root);
            }
        }
        // Malformed cyclic parent links must not recurse or hang the editor.
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            if (!nodes[i].state) {
                walk(i);
            }
        }
        std::set<std::size_t> seen;
        for (auto i : preorder) {
            const auto source = nodes[i].source;
            if (source != SIZE_MAX && seen.insert(source).second) {
                icons_.push_back({nodes[i].entity, nodes[source].entity, nodes[source].kind});
            }
        }
    }

  public:
    GizmoIcons() = default;
    GizmoIcons(const GizmoIcons&) = delete;
    GizmoIcons& operator=(const GizmoIcons&) = delete;
    ~GizmoIcons() {
        glDeleteTextures(Count, textures_.data());
    }
    void draw(World& world,
              const Mat4& vp,
              const EditorRect& rect,
              ImDrawList* draw,
              float opacity,
              float size) {
        if (!draw || rect.width <= 0 || rect.height <= 0 || !std::isfinite(opacity) ||
            !std::isfinite(size) || opacity <= 0) {
            return;
        }
        opacity = std::clamp(opacity, 0.f, 1.f);
        size = std::clamp(size, 8.f, 128.f);
        prepare(world);
        struct Projected {
            const Icon* icon;
            ImVec2 center;
            float depth;
        };
        std::vector<Projected> projected;
        for (const auto& icon : icons_) {
            if (!world.alive(icon.owner) || !world.alive(icon.source)) {
                continue;
            }
            const auto* pose = world.tryGet<Transform>(icon.source);
            if (!pose) {
                continue;
            }
            const auto p = pose->position;
            const float w = vp.m[3] * p.x + vp.m[7] * p.y + vp.m[11] * p.z + vp.m[15];
            if (!std::isfinite(w) || w <= .001f) {
                continue;
            }
            const float x = (vp.m[0] * p.x + vp.m[4] * p.y + vp.m[8] * p.z + vp.m[12]) / w;
            const float y = (vp.m[1] * p.x + vp.m[5] * p.y + vp.m[9] * p.z + vp.m[13]) / w;
            const float z = (vp.m[2] * p.x + vp.m[6] * p.y + vp.m[10] * p.z + vp.m[14]) / w;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || z < -1 || z > 1) {
                continue;
            }
            const ImVec2 center(rect.x + (x + 1) * .5f * rect.width,
                                rect.y + (1 - y) * .5f * rect.height);
            if (center.x + size * .5f < rect.x || center.x - size * .5f > rect.x + rect.width ||
                center.y + size * .5f < rect.y || center.y - size * .5f > rect.y + rect.height) {
                continue;
            }
            projected.push_back({&icon, center, z});
        }
        std::stable_sort(projected.begin(), projected.end(), [](const auto& a, const auto& b) {
            return a.depth > b.depth;
        });
        draw->PushClipRect(
            ImVec2(rect.x, rect.y), ImVec2(rect.x + rect.width, rect.y + rect.height), true);
        for (const auto& item : projected) {
            const auto center = item.center;
            const float alpha = opacity * (isActive(world, item.icon->source) ? 1.f : .4f);
            const auto tint = IM_COL32(255, 255, 255, int(alpha * 255));
            if (const auto image = texture(item.icon->kind)) {
                draw->AddImage(static_cast<ImTextureID>(image),
                               ImVec2(center.x - size * .5f, center.y - size * .5f),
                               ImVec2(center.x + size * .5f, center.y + size * .5f),
                               ImVec2(0, 0),
                               ImVec2(1, 1),
                               tint);
            } else if (item.icon->kind == Particles) {
                const auto gold = IM_COL32(255, 194, 58, int(alpha * 255));
                const float r = size * .28f;
                draw->AddQuadFilled(ImVec2(center.x, center.y - r),
                                    ImVec2(center.x + r * .35f, center.y),
                                    ImVec2(center.x, center.y + r),
                                    ImVec2(center.x - r * .35f, center.y),
                                    gold);
                draw->AddQuadFilled(ImVec2(center.x - r, center.y),
                                    ImVec2(center.x, center.y - r * .35f),
                                    ImVec2(center.x + r, center.y),
                                    ImVec2(center.x, center.y + r * .35f),
                                    gold);
                draw->AddCircleFilled(ImVec2(center.x + r, center.y - r),
                                      size * .07f,
                                      IM_COL32(90, 210, 255, int(alpha * 255)));
            } else {
                draw->AddCircleFilled(center, size * .3f, IM_COL32(48, 110, 180, int(alpha * 220)));
                draw->AddCircle(center, size * .3f, tint, 24, 1.5f);
                const char letter[]{char('A' + int(item.icon->kind)), 0};
                const auto text = ImGui::CalcTextSize(letter);
                draw->AddText(
                    ImVec2(center.x - text.x * .5f, center.y - text.y * .5f), tint, letter);
            }
        }
        draw->PopClipRect();
    }
};
