// GLAD must precede Qt's platform OpenGL headers in this translation unit.
// clang-format off
#include <glad/gl.h>
// clang-format on
#include "editor_qt/scene_view.hpp"
#include "core/hierarchy.hpp"
#include "rendering/graphics_context.hpp"
#include "rendering/renderer.hpp"
#include "rendering/shader_data.hpp"
#include "terrain/terrain_io.hpp"
#include "terrain/terrain_tools.hpp"
#include "terrain/tree_prefabs.hpp"
#include <QCoreApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <exception>
#include <limits>

namespace {
bool qtContextCurrent() {
    return QOpenGLContext::currentContext() != nullptr;
}
GLADapiproc qtGlProc(const char* name) {
    auto* context = QOpenGLContext::currentContext();
    return context ? reinterpret_cast<GLADapiproc>(context->getProcAddress(name)) : nullptr;
}
} // namespace
struct QtSceneView::Backend {
    Renderer renderer;
    AssetManager assets;
    Terrains::TreePrefabs trees;
};
QtSceneView::QtSceneView(World& world, QWidget* parent) : QOpenGLWidget(parent), world_(world) {
    setMinimumSize(320, 240);
    setFocusPolicy(Qt::StrongFocus);
    setToolTip(
        "Click: select · Drag an axis handle: transform · Alt+left: orbit · Middle/right: pan · Wheel: zoom · W/E/R: move/rotate/scale · Escape: cancel drag");
}
QtSceneView::~QtSceneView() {
    QObject::disconnect(contextCleanup_);
    if (context()) {
        makeCurrent();
        cleanup();
        doneCurrent();
    }
}
void QtSceneView::cleanup() {
    ready_ = false;
    if (!backend_) {
        return;
    }
    world_.eachMutable<MeshRenderer>([](Entity, MeshRenderer& mesh) {
        mesh.meshLease = {};
        mesh.shaderLease = {};
        mesh.textureLease = {};
        mesh.modelLease.reset();
        mesh.materialLease.reset();
    });
    backend_->renderer.shutdown();
    // Keep renderer slot generations across context recreation: Undo snapshots
    // may still hold old GPU handles, which must never alias new model slots.
}
void QtSceneView::fail(const QString& message) {
    ready_ = false;
    if (reportError) {
        reportError(message);
    }
}
void QtSceneView::initializeGL() {
    GraphicsContext::hostCurrent = qtContextCurrent;
    contextCleanup_ = connect(
        context(),
        &QOpenGLContext::aboutToBeDestroyed,
        this,
        [this] {
            makeCurrent();
            cleanup();
            doneCurrent();
        },
        Qt::DirectConnection);
    try {
        // Do not invoke shutdown on an uninitialized GL function table.
        if (!gladLoadGL(qtGlProc) || !GLAD_GL_VERSION_3_3) {
            fail("A desktop OpenGL 3.3 context is required.");
            return;
        }
        if (!backend_) {
            backend_ = std::make_unique<Backend>();
        }
        engineDataRoot =
            std::filesystem::u8path(QCoreApplication::applicationDirPath().toStdString()) / "data";
        if (!backend_->renderer.init(qtGlProc)) {
            fail(
                "Production renderer initialization failed; verify desktop OpenGL 3.3 and engine data/shaders.");
            cleanup();
            return;
        }
        const auto old = meshes_;
        const std::array<MeshData, 6> geometry{makeGrid(40, 1),
                                               makePlane(2, 2),
                                               makeBox({1, 1, 1}),
                                               makeSphere(.5f),
                                               makeCapsule(.5f, 1),
                                               makeCone(.5f, 1)};
        for (std::size_t i = 0; i < geometry.size(); ++i) {
            meshes_[i] = backend_->renderer.createMesh(geometry[i]);
        }
        world_.eachMutable<MeshRenderer>([&](Entity, MeshRenderer& mesh) {
            if (mesh.model.empty()) {
                for (std::size_t i = 0; i < old.size(); ++i) {
                    if (mesh.mesh.id == old[i].id) {
                        mesh.mesh = meshes_[i];
                        break;
                    }
                }
            }
            if (!mesh.model.empty()) {
                mesh.mesh = {};
            }
        });
        ready_ = true;
        ++contextInitializations_;
    } catch (const std::exception& error) {
        fail(QString::fromUtf8(error.what()));
        cleanup();
    }
}
void QtSceneView::paintGL() {
    if (!ready_ || !backend_) {
        return;
    }
    try {
        // QOpenGLWidget's FBO is nonzero and can change after resizing/reparenting.
        glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        const int w = qRound(width() * devicePixelRatioF()),
                  h = qRound(height() * devicePixelRatioF());
        auto& renderer = backend_->renderer;
        if (!assetRoot_.empty()) {
            backend_->assets.root = assetRoot_;
            renderer.setAssetRoot(assetRoot_);
            Terrains::update(world_, backend_->assets);
            backend_->trees.update(world_, backend_->assets, meshes_);
        }
        world_.eachMutable<MeshRenderer>([&](Entity, MeshRenderer& mesh) {
            if (mesh.model.empty() && mesh.mesh && mesh.mesh.index() < meshes_.size()) {
                mesh.mesh = meshes_[mesh.mesh.index()];
            }
        });
        updateHierarchy(world_);
        renderer.beginFrame();
        const auto vp = camera_.viewProjection(float(width()) / std::max(1, height()));
        renderer.draw(world_, vp, std::max(1, w), std::max(1, h), camera_.position());
        renderer.drawEditorGrid(GridSettings{}, vp);
        drawOverlay();
        ++renderedFrames_;
        bool wind = false;
        world_.eachReadOnly<Wind>([&](Entity e, const Wind& value) {
            wind |= value.enabled && isActive(world_, e) && value.strength > 0;
        });
        if (renderer.streaming() || backend_->trees.streaming() || wind) {
            QTimer::singleShot(33, this, [this] {
                if (isVisible()) {
                    update();
                }
            });
        }
    } catch (const std::exception& error) {
        fail(QString::fromUtf8(error.what()));
    }
}
namespace {
float screenDot(QPointF a, QPointF b) {
    return float(a.x() * b.x() + a.y() * b.y());
}
Vec3 axisVector(int axis) {
    return axis == 0 ? Vec3{1, 0, 0} : axis == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
}
float& axisValue(Vec3& value, int axis) {
    return axis == 0 ? value.x : axis == 1 ? value.y : value.z;
}
} // namespace
void QtSceneView::setSelection(Entity entity) {
    if (entity == selected_) {
        return;
    }
    cancelManipulation();
    selected_ = entity;
    gizmoVisible_.fill(false);
    update();
}
void QtSceneView::cancelManipulation() {
    if (dragAxis_ < 0) {
        return;
    }
    dragAxis_ = -1;
    dragged_ = true;
    if (auto* transform = world_.tryGet<Transform>(selected_)) {
        *transform = dragOriginal_;
        updateHierarchy(world_);
    }
    if (manipulationFinished) {
        manipulationFinished(false);
    }
    update();
}
bool QtSceneView::project(Vec3 world, QPointF& screen) const {
    const auto matrix = camera_.viewProjection(float(width()) / std::max(1, height()));
    const auto* m = matrix.m;
    const float w = m[3] * world.x + m[7] * world.y + m[11] * world.z + m[15];
    if (!std::isfinite(w) || w <= .0001f) {
        return false;
    }
    const float x = (m[0] * world.x + m[4] * world.y + m[8] * world.z + m[12]) / w;
    const float y = (m[1] * world.x + m[5] * world.y + m[9] * world.z + m[13]) / w;
    const float z = (m[2] * world.x + m[6] * world.y + m[10] * world.z + m[14]) / w;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || z < -1 || z > 1) {
        return false;
    }
    screen = {(x + 1) * width() * .5, (1 - y) * height() * .5};
    return true;
}
bool QtSceneView::bounds(Entity entity, Vec3& low, Vec3& high) const {
    if (!backend_) {
        return false;
    }
    if (const auto* terrain = world_.tryGet<Terrain>(entity); terrain && terrain->data) {
        const auto& data = *terrain->data;
        bool first = true;
        for (int z = 0; z < Terrains::chunkCount(data); ++z) {
            for (int x = 0; x < Terrains::chunkCount(data); ++x) {
                const auto& box = Terrains::chunkBounds(data, x, z);
                const auto a = box.center - box.extent, b = box.center + box.extent;
                if (first) {
                    low = a;
                    high = b;
                    first = false;
                } else {
                    low = {std::min(low.x, a.x), std::min(low.y, a.y), std::min(low.z, a.z)};
                    high = {std::max(high.x, b.x), std::max(high.y, b.y), std::max(high.z, b.z)};
                }
            }
        }
        return !first;
    }
    if (const auto* mesh = world_.tryGet<MeshRenderer>(entity)) {
        return backend_->renderer.meshBounds(mesh->mesh, low, high);
    }
    low = {-.2f, -.2f, -.2f};
    high = {.2f, .2f, .2f};
    return world_.has<Transform>(entity);
}
void QtSceneView::pick(QPointF position) {
    if (!ready_ || !backend_) {
        return;
    }
    const auto ray = camera_.rayThrough(float(position.x()) / std::max(1, width()),
                                        float(position.y()) / std::max(1, height()),
                                        float(width()) / std::max(1, height()));
    float nearest = std::numeric_limits<float>::max();
    Entity result;
    world_.eachReadOnly<Transform>([&](Entity e, const Transform& transform) {
        if (world_.has<TerrainTreeMember>(e) || !isActive(world_, e) ||
            std::abs(transform.scale.x * transform.scale.y * transform.scale.z) < 1e-9f) {
            return;
        }
        const auto q = normalize(transform.rotation);
        const Quat inverse{-q.x, -q.y, -q.z, q.w};
        auto divide = [&](Vec3 v) {
            return Vec3{v.x / transform.scale.x, v.y / transform.scale.y, v.z / transform.scale.z};
        };
        const Ray local{divide(rotateVector(inverse, ray.origin - transform.position)),
                        divide(rotateVector(inverse, ray.direction))};
        if (const auto* terrain = world_.tryGet<Terrain>(e); terrain && terrain->data) {
            Vec3 hit;
            if (Terrains::intersect(*terrain->data, local.origin, local.direction, hit)) {
                const auto point =
                    transform.position + rotateVector(transform.rotation, hit * transform.scale);
                const float distance = dot(point - ray.origin, ray.direction);
                if (distance >= 0 && distance < nearest) {
                    nearest = distance;
                    result = e;
                }
            }
            return;
        }
        Vec3 low, high;
        if (!bounds(e, low, high)) {
            return;
        }
        float enter = 0, exit = nearest;
        for (int axis = 0; axis < 3; ++axis) {
            const float origin = axis == 0   ? local.origin.x
                                 : axis == 1 ? local.origin.y
                                             : local.origin.z;
            const float direction = axis == 0   ? local.direction.x
                                    : axis == 1 ? local.direction.y
                                                : local.direction.z;
            const float lo = axis == 0   ? low.x
                             : axis == 1 ? low.y
                                         : low.z,
                        hi = axis == 0   ? high.x
                             : axis == 1 ? high.y
                                         : high.z;
            if (std::abs(direction) < 1e-9f) {
                if (origin < lo || origin > hi) {
                    return;
                }
                continue;
            }
            float a = (lo - origin) / direction, b = (hi - origin) / direction;
            if (a > b) {
                std::swap(a, b);
            }
            enter = std::max(enter, a);
            exit = std::min(exit, b);
            if (enter > exit) {
                return;
            }
        }
        if (enter < nearest) {
            nearest = enter;
            result = e;
        }
    });
    setSelection(result);
    if (selectionChanged) {
        selectionChanged(result);
    }
}
void QtSceneView::drawOverlay() {
    gizmoVisible_.fill(false);
    const auto* transform = world_.tryGet<Transform>(selected_);
    if (!transform) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    Vec3 low, high;
    if (bounds(selected_, low, high)) {
        std::array<QPointF, 8> corners;
        std::array<bool, 8> visible;
        for (int i = 0; i < 8; ++i) {
            const Vec3 local{
                i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
            visible[i] = project(transform->position +
                                     rotateVector(transform->rotation, local * transform->scale),
                                 corners[i]);
        }
        painter.setPen(QPen(QColor(255, 199, 65), 1.5));
        for (int i = 0; i < 8; ++i) {
            for (int bit : {1, 2, 4}) {
                if (!(i & bit) && visible[i] && visible[i | bit]) {
                    painter.drawLine(corners[i], corners[i | bit]);
                }
            }
        }
    }
    if (!project(transform->position, gizmoOrigin_)) {
        return;
    }
    const auto delta = transform->position - camera_.position();
    gizmoLength_ =
        std::max(.05f,
                 (camera_.orthographic ? camera_.distance : std::sqrt(dot(delta, delta))) *
                     std::tan(camera_.fieldOfView * .5f) * .2f);
    const QColor colors[]{QColor(238, 91, 85), QColor(99, 210, 110), QColor(87, 163, 246)};
    for (int axis = 0; axis < 3; ++axis) {
        auto& end = gizmoEnds_[axis];
        const auto direction = tool_ == Tool::Scale
                                   ? rotateVector(transform->rotation, axisVector(axis))
                                   : axisVector(axis);
        if (!project(transform->position + direction * gizmoLength_, end) ||
            screenDot(end - gizmoOrigin_, end - gizmoOrigin_) < 64) {
            continue;
        }
        gizmoVisible_[axis] = true;
        const auto color = axis == dragAxis_ ? QColor(255, 219, 90) : colors[axis];
        painter.setPen(QPen(color.darker(190), 5));
        painter.drawLine(gizmoOrigin_, end);
        painter.setPen(QPen(color.lighter(125), 3));
        painter.drawLine(gizmoOrigin_, end);
        QLinearGradient gloss(end - QPointF(0, 5), end + QPointF(0, 5));
        gloss.setColorAt(0, color.lighter(180));
        gloss.setColorAt(.45, color.lighter(120));
        gloss.setColorAt(.55, color);
        gloss.setColorAt(1, color.darker(150));
        painter.setBrush(gloss);
        painter.setPen(QPen(color.darker(180), 1));
        if (tool_ == Tool::Scale) {
            painter.drawRect(QRectF(end - QPointF(5, 5), QSizeF(10, 10)));
        } else {
            painter.drawEllipse(end, 5, 5);
        }
        painter.drawText(end + QPointF(7, -7), QString(QChar('X' + axis)));
    }
    painter.setPen(Qt::white);
    painter.drawText(QPointF(12, 22),
                     tool_ == Tool::Move     ? "Move — world axes (W)"
                     : tool_ == Tool::Rotate ? "Rotate — world axes (E)"
                                             : "Scale — local components (R)");
}
void QtSceneView::mousePressEvent(QMouseEvent* event) {
    if (!ready_) {
        event->ignore();
        return;
    }
    if (dragAxis_ >= 0) {
        cancelManipulation();
        event->accept();
        return;
    }
    previous_ = press_ = event->position();
    dragged_ = false;
    setFocus();
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier) &&
        world_.has<Transform>(selected_)) {
        float nearest = 100;
        for (int axis = 0; axis < 3; ++axis) {
            if (!gizmoVisible_[axis]) {
                continue;
            }
            const auto direction = gizmoEnds_[axis] - gizmoOrigin_;
            const float length = screenDot(direction, direction);
            const float along = screenDot(press_ - gizmoOrigin_, direction) / length;
            if (along < .18f || along > 1.2f) {
                continue;
            }
            const auto offset = press_ - (gizmoOrigin_ + direction * std::clamp(along, 0.f, 1.f));
            const float distance = screenDot(offset, offset);
            if (distance < nearest) {
                nearest = distance;
                dragAxis_ = axis;
            }
        }
        if (dragAxis_ >= 0) {
            dragOriginal_ = world_.get<Transform>(selected_);
            dragOrigin_ = press_;
            dragDirection_ = gizmoEnds_[dragAxis_] - gizmoOrigin_;
            dragLength_ = gizmoLength_;
            if (manipulationStarted) {
                manipulationStarted();
            }
        }
    }
    event->accept();
}
void QtSceneView::mouseMoveEvent(QMouseEvent* event) {
    const auto delta = event->position() - previous_;
    previous_ = event->position();
    if (screenDot(previous_ - press_, previous_ - press_) > 16) {
        dragged_ = true;
    }
    if (dragAxis_ >= 0) {
        if (!(event->buttons() & Qt::LeftButton)) {
            cancelManipulation();
            return;
        }
        auto* transform = world_.tryGet<Transform>(selected_);
        if (!transform) {
            cancelManipulation();
            return;
        }
        const float amount = screenDot(previous_ - dragOrigin_, dragDirection_) /
                             std::max(1.f, screenDot(dragDirection_, dragDirection_));
        const bool snap = event->modifiers() & Qt::ControlModifier;
        *transform = dragOriginal_;
        if (tool_ == Tool::Move) {
            float distance = amount * dragLength_;
            if (snap) {
                distance = std::round(distance * 2) / 2;
            }
            transform->position = transform->position + axisVector(dragAxis_) * distance;
        } else if (tool_ == Tool::Rotate) {
            float angle = amount * kPi;
            if (snap) {
                angle = std::round(angle / radians(15)) * radians(15);
            }
            transform->rotation =
                composeRotation(axisAngle(axisVector(dragAxis_), angle), dragOriginal_.rotation);
        } else {
            float factor = std::max(.001f, 1 + amount);
            if (snap) {
                factor = std::max(.1f, std::round(factor * 10) / 10);
            }
            axisValue(transform->scale, dragAxis_) *= factor;
        }
        // Clamp only the edited component; do not alter unrelated authored axes.
        if (tool_ == Tool::Move) {
            axisValue(transform->position, dragAxis_) =
                std::clamp(axisValue(transform->position, dragAxis_), -100000.f, 100000.f);
        }
        if (tool_ == Tool::Scale) {
            axisValue(transform->scale, dragAxis_) =
                std::clamp(axisValue(transform->scale, dragAxis_), -100000.f, 100000.f);
        }
        updateHierarchy(world_);
        if (manipulationPreview) {
            manipulationPreview();
        }
        update();
        event->accept();
        return;
    }
    if ((event->buttons() & Qt::LeftButton) && (event->modifiers() & Qt::AltModifier)) {
        camera_.yaw -= float(delta.x()) * .005f;
        camera_.pitch =
            std::clamp(camera_.pitch + float(delta.y()) * .005f, radians(-89), radians(89));
    } else if (event->buttons() & (Qt::MiddleButton | Qt::RightButton)) {
        const float scale = 2 * camera_.halfHeight() / std::max(1, height());
        camera_.target = camera_.target + camera_.right() * (-float(delta.x()) * scale) +
                         camera_.up() * (float(delta.y()) * scale);
    } else {
        return;
    }
    update();
    event->accept();
}
void QtSceneView::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragAxis_ >= 0) {
        dragAxis_ = -1;
        updateHierarchy(world_);
        if (manipulationFinished) {
            manipulationFinished(true);
        }
        update();
    } else if (event->button() == Qt::LeftButton && !dragged_ &&
               !(event->modifiers() & Qt::AltModifier)) {
        pick(event->position());
    }
    event->accept();
}
void QtSceneView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        cancelManipulation();
        event->accept();
        return;
    }
    if (event->modifiers() == Qt::NoModifier &&
        (event->key() == Qt::Key_W || event->key() == Qt::Key_E || event->key() == Qt::Key_R)) {
        const auto tool = event->key() == Qt::Key_W   ? Tool::Move
                          : event->key() == Qt::Key_E ? Tool::Rotate
                                                      : Tool::Scale;
        setTool(tool);
        if (toolChanged) {
            toolChanged(tool);
        }
        event->accept();
        return;
    }
    QOpenGLWidget::keyPressEvent(event);
}
void QtSceneView::focusOutEvent(QFocusEvent* event) {
    cancelManipulation();
    QOpenGLWidget::focusOutEvent(event);
}
void QtSceneView::wheelEvent(QWheelEvent* event) {
    camera_.distance =
        std::clamp(camera_.distance * std::exp(-float(event->angleDelta().y()) / 1200), .1f, 150.f);
    update();
    event->accept();
}
void QtSceneView::focusEntity(Entity entity) {
    cancelManipulation();
    if (const auto* transform = world_.tryGet<Transform>(entity)) {
        const auto scale = transform->scale;
        Vec3 center = transform->position, low, high;
        float radius = std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z), .1f});
        if (bounds(entity, low, high)) {
            center = center + rotateVector(transform->rotation, ((low + high) * .5f) * scale);
            const auto extent = (high - low) * .5f * scale;
            radius = std::max(std::sqrt(dot(extent, extent)), .1f);
        }
        camera_.focus(center, radius, float(width()) / std::max(1, height()));
        update();
    }
}
