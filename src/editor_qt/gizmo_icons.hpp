#pragma once
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include "core/math.hpp"
#include "rendering/shader_data.hpp"
#include <QCoreApplication>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPolygonF>
#include <QString>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

// Component gizmo icons for the Qt viewport: the legacy editor's fixed artwork
// (data/editor/gizmos/*.png) drawn at the owning component's world position.
// They are editor artwork, not asset thumbnails. Empty parents inherit the first
// supported descendant's icon at that component's position, and overlapping
// copies of one inherited icon are coalesced, exactly like the legacy
// GizmoIcons. Icons are painted with QPainter over the rendered frame.
class QtGizmoIcons {
  public:
    enum class Kind {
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

  private:
    inline static constexpr const char* files_[std::size_t(Kind::Count)]{"particles",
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
    std::array<QImage, std::size_t(Kind::Count)> textures_{};
    std::array<bool, std::size_t(Kind::Count)> attempted_{};
    struct Node {
        Entity entity{};
        Kind kind = Kind::None;
        std::vector<std::size_t> children;
        std::size_t source = SIZE_MAX;
        unsigned char state = 0;
    };
    struct Icon {
        Entity owner{}, source{};
        Kind kind = Kind::None;
    };
    std::vector<Icon> icons_;
    static std::uint64_t key(Entity e) {
        return (std::uint64_t(e.generation) << 32) | e.index;
    }
    static Kind component(World& world, Entity e, int id) {
        switch (id) {
        case 1:
            return world.has<RigidBody>(e) ? Kind::Body : Kind::None;
        case 6:
            return world.has<Camera>(e) ? Kind::CameraIcon : Kind::None;
        case 7:
            return world.has<AudioSource>(e) ? Kind::Audio : Kind::None;
        case 8:
            return world.has<AudioListener>(e) ? Kind::Audio : Kind::None;
        case 9:
            return world.has<DirectionalLight>(e) ? Kind::Sun : Kind::None;
        case 10:
            return world.has<PointLight>(e) ? Kind::Point : Kind::None;
        case 11:
            return world.has<SpotLight>(e) ? Kind::Spot : Kind::None;
        case 15:
            return world.has<Raycast>(e) ? Kind::Ray : Kind::None;
        case 16:
            return world.has<Animation>(e) ? Kind::AnimationIcon : Kind::None;
        case 17:
            return world.has<ParticleSystem>(e) ? Kind::Particles : Kind::None;
        case 18:
            return world.has<Laser>(e) ? Kind::LaserIcon : Kind::None;
        case 20:
            return world.has<Terrain>(e) ? Kind::TerrainIcon : Kind::None;
        case 25:
            return world.has<Vehicle>(e) ? Kind::VehicleIcon : Kind::None;
        case 29:
            return world.has<NavMeshAgent>(e) ? Kind::Navigation : Kind::None;
        case 30:
            return world.has<NavMeshObstacle>(e) ? Kind::Obstacle : Kind::None;
        case 31:
            return world.has<Animator>(e) ? Kind::AnimatorIcon : Kind::None;
        case 35:
            return world.has<Timer>(e) ? Kind::TimerIcon : Kind::None;
        default:
            return Kind::None;
        }
    }
    // The icon comes from the component the Inspector shows first.
    static Kind own(World& world, Entity e) {
        if (!world.has<Transform>(e)) {
            return Kind::None;
        }
        if (const auto* order = world.tryGet<InspectorOrder>(e)) {
            for (int id : order->types) {
                const auto kind = component(world, e, id);
                if (kind != Kind::None) {
                    return kind;
                }
            }
        }
        // The Inspector appends any component omitted from an authored order.
        for (int id : {1, 6, 9, 10, 11, 8, 7, 15, 16, 17, 18, 20, 25, 29, 30, 31, 35}) {
            const auto kind = component(world, e, id);
            if (kind != Kind::None) {
                return kind;
            }
        }
        return Kind::None;
    }
    const QImage& texture(Kind kind) {
        const auto index = std::size_t(kind);
        if (attempted_[index]) {
            return textures_[index];
        }
        attempted_[index] = true;
        // The Particles design deliberately uses the vector fallback.
        if (kind == Kind::Particles) {
            return textures_[index];
        }
        try {
            const auto root = engineDataRoot.empty()
                                  ? std::filesystem::u8path(
                                        QCoreApplication::applicationDirPath().toStdString()) /
                                        "data"
                                  : engineDataRoot;
            const auto path = root / "editor/gizmos" / (std::string(files_[index]) + ".png");
            const auto bytes = std::filesystem::file_size(path);
            if (!bytes || bytes > 4 * 1024 * 1024) {
                throw std::runtime_error("Invalid gizmo image size");
            }
            QImageReader reader(QString::fromStdWString(path.wstring()));
            const QImage image = reader.read();
            if (image.isNull() || image.width() <= 0 || image.height() <= 0 ||
                image.width() > 512 || image.height() > 512) {
                throw std::runtime_error("Invalid gizmo image dimensions");
            }
            textures_[index] = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        } catch (const std::exception& error) {
            qWarning("Gizmo %s: %s", files_[index], error.what());
        }
        return textures_[index];
    }
    void prepare(World& world) {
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
        // Iterative post-order walk: malformed cyclic parent links must not
        // recurse or hang the editor.
        auto walk = [&](std::size_t root) {
            stack.push_back({root, false});
            while (!stack.empty()) {
                const auto [i, exit] = stack.back();
                stack.pop_back();
                auto& node = nodes[i];
                if (exit) {
                    node.source = node.kind != Kind::None ? i : SIZE_MAX;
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
    // Draws the icons over the frame rendered with `vp`, inside `rect`.
    void draw(World& world,
              const Mat4& vp,
              QPainter& painter,
              const QRectF& rect,
              float opacity,
              float size) {
        if (rect.width() <= 0 || rect.height() <= 0 || !std::isfinite(opacity) ||
            !std::isfinite(size) || opacity <= 0) {
            return;
        }
        opacity = std::clamp(opacity, 0.f, 1.f);
        size = std::clamp(size, 8.f, 128.f);
        prepare(world);
        struct Projected {
            const Icon* icon;
            QPointF center;
            float depth;
        };
        std::vector<Projected> projected;
        const auto* m = vp.m;
        for (const auto& icon : icons_) {
            if (!world.alive(icon.owner) || !world.alive(icon.source)) {
                continue;
            }
            const auto* pose = world.tryGet<Transform>(icon.source);
            if (!pose) {
                continue;
            }
            const auto p = pose->position;
            const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
            if (!std::isfinite(w) || w <= .001f) {
                continue;
            }
            const float x = (m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12]) / w;
            const float y = (m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13]) / w;
            const float z = (m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]) / w;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || z < -1 || z > 1) {
                continue;
            }
            const QPointF center(rect.x() + (x + 1) * .5f * rect.width(),
                                 rect.y() + (1 - y) * .5f * rect.height());
            if (center.x() + size * .5f < rect.x() ||
                center.x() - size * .5f > rect.x() + rect.width() ||
                center.y() + size * .5f < rect.y() ||
                center.y() - size * .5f > rect.y() + rect.height()) {
                continue;
            }
            projected.push_back({&icon, center, z});
        }
        std::stable_sort(projected.begin(),
                         projected.end(),
                         [](const Projected& a, const Projected& b) { return a.depth > b.depth; });
        painter.save();
        painter.setClipRect(rect, Qt::IntersectClip);
        for (const auto& item : projected) {
            const auto center = item.center;
            // Inactive sources are dimmed, exactly like the legacy viewport.
            const float alpha = opacity * (isActive(world, item.icon->source) ? 1.f : .4f);
            painter.setOpacity(alpha);
            const auto& image = texture(item.icon->kind);
            if (!image.isNull()) {
                painter.drawImage(
                    QRectF(center.x() - size * .5f, center.y() - size * .5f, size, size), image);
                continue;
            }
            painter.setRenderHint(QPainter::Antialiasing);
            if (item.icon->kind == Kind::Particles) {
                const QColor gold(255, 194, 58);
                const float r = size * .28f;
                painter.setPen(Qt::NoPen);
                painter.setBrush(gold);
                painter.drawPolygon(QPolygonF{
                    QPointF(center.x(), center.y() - r),
                    QPointF(center.x() + r * .35f, center.y()),
                    QPointF(center.x(), center.y() + r),
                    QPointF(center.x() - r * .35f, center.y()),
                });
                painter.drawPolygon(QPolygonF{
                    QPointF(center.x() - r, center.y()),
                    QPointF(center.x(), center.y() - r * .35f),
                    QPointF(center.x() + r, center.y()),
                    QPointF(center.x(), center.y() + r * .35f),
                });
                painter.setBrush(QColor(90, 210, 255));
                painter.drawEllipse(
                    QPointF(center.x() + r, center.y() - r), size * .07f, size * .07f);
                continue;
            }
            // Missing artwork: the legacy lettered disc fallback.
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(48, 110, 180, 220));
            painter.drawEllipse(center, size * .3f, size * .3f);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255), 1.5));
            painter.drawEllipse(center, size * .3f, size * .3f);
            QFont font = painter.font();
            font.setPixelSize(std::max(6, int(size * .5)));
            font.setBold(true);
            painter.setFont(font);
            painter.setPen(QColor(255, 255, 255));
            painter.drawText(
                QRectF(center.x() - size * .3f, center.y() - size * .3f, size * .6f, size * .6f),
                Qt::AlignCenter,
                QString(QChar('A' + int(item.icon->kind))));
        }
        painter.restore();
    }
};
