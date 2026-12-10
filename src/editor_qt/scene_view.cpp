// GLAD must precede Qt's platform OpenGL headers in this translation unit.
// clang-format off
#include <glad/gl.h>
// clang-format on
#include "editor_qt/scene_view.hpp"
#include "core/hierarchy.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/scene_picking.hpp"
#include "editor_qt/play_mode.hpp"
#include "effects/environment.hpp"
#include "models/collider_source.hpp"
#include "rendering/graphics_context.hpp"
#include "rendering/renderer.hpp"
#include "rendering/scene_surface.hpp"
#include "rendering/shader_data.hpp"
#include "scene/scene_camera.hpp"
#include "terrain/terrain_io.hpp"
#include "terrain/terrain_tools.hpp"
#include "terrain/tree_prefabs.hpp"
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QTimer>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <map>
#include <set>

namespace {
// Qt key codes to SDL scancodes for gameplay bindings. Letters, digits and the
// navigation/editing keys cover the bindings the engine ships with.
int qtScancode(int key) {
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return SDL_SCANCODE_A + (key - Qt::Key_A);
    }
    if (key >= Qt::Key_1 && key <= Qt::Key_9) {
        return SDL_SCANCODE_1 + (key - Qt::Key_1);
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
        return SDL_SCANCODE_F1 + (key - Qt::Key_F1);
    }
    switch (key) {
    case Qt::Key_0:
        return SDL_SCANCODE_0;
    case Qt::Key_Space:
        return SDL_SCANCODE_SPACE;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return SDL_SCANCODE_RETURN;
    case Qt::Key_Escape:
        return SDL_SCANCODE_ESCAPE;
    case Qt::Key_Backspace:
        return SDL_SCANCODE_BACKSPACE;
    case Qt::Key_Tab:
        return SDL_SCANCODE_TAB;
    case Qt::Key_Shift:
        return SDL_SCANCODE_LSHIFT;
    case Qt::Key_Control:
        return SDL_SCANCODE_LCTRL;
    case Qt::Key_Alt:
        return SDL_SCANCODE_LALT;
    case Qt::Key_Up:
        return SDL_SCANCODE_UP;
    case Qt::Key_Down:
        return SDL_SCANCODE_DOWN;
    case Qt::Key_Left:
        return SDL_SCANCODE_LEFT;
    case Qt::Key_Right:
        return SDL_SCANCODE_RIGHT;
    default:
        return 0;
    }
}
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
    SceneSurface cameraSurface; // Released with the view's GL context current.
};
QtSceneView::QtSceneView(World& world, QWidget* parent) : QOpenGLWidget(parent), world_(world) {
    setMinimumSize(320, 240);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true); // Terrain brush ring follows the pointer without a drag.
    setToolTip(
        "Click: select · Drag axes, plane/center squares or rotation rings: transform · Alt+left: orbit · Right-drag: free-look · Middle-drag: pan · Wheel: zoom · W/E/R: move/rotate/scale · Escape: cancel drag");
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
    cancelManipulation();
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
    backend_->cameraSurface.clear(); // Its FBO belongs to the context going away.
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
    const auto paintStarted = FrameProfiler::Clock::now();
    // Outside Play a repaint is the whole frame; a Play frame is opened by the
    // host's frame timer and only the render is attributed here.
    const bool ownFrame = profiler && !profiler->recording;
    if (ownFrame) {
        profiler->begin(true);
    }
    try {
        // QOpenGLWidget's FBO is nonzero and can change after resizing/reparenting.
        glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        const int w = qRound(width() * devicePixelRatioF()),
                  h = qRound(height() * devicePixelRatioF());
        auto& renderer = backend_->renderer;
        bool treeHierarchyUpdated = false;
        if (!assetRoot_.empty()) {
            backend_->assets.root = assetRoot_;
            renderer.setAssetRoot(assetRoot_);
            Terrains::update(world_, backend_->assets);
            treeHierarchyUpdated = backend_->trees.update(world_, backend_->assets, meshes_);
        }
        world_.eachMutable<MeshRenderer>([&](Entity, MeshRenderer& mesh) {
            if (mesh.model.empty() && mesh.mesh && mesh.mesh.index() < meshes_.size()) {
                mesh.mesh = meshes_[mesh.mesh.index()];
            }
        });
        if (!treeHierarchyUpdated) {
            updateHierarchy(world_);
        }
        renderer.gpuInstancing = preferences_.instancing;
        renderer.setShadowSettings(shadowSettings_);
        renderer.beginFrame();
        Mat4 vp = camera_.viewProjection(float(width()) / std::max(1, height()));
        Vec3 eye = camera_.position();
        const CameraEffects* effects = nullptr;
        std::uint64_t cameraKey = 0;
        playFrame_ = playCamera && playCamera(vp, eye, &effects, cameraKey);
        const bool previewLighting = !play_ || !play_->active();
        renderer.draw(world_,
                      vp,
                      std::max(1, w),
                      std::max(1, h),
                      eye,
                      0,
                      0,
                      !playFrame_,
                      effects,
                      cameraKey,
                      {},
                      false,
                      previewLighting);
        auto grid = preferences_.grid;
        grid.visible = grid.visible && !playFrame_;
        renderer.drawEditorGrid(grid, vp);
        if (!playFrame_ && navigationMesh) {
            if (const auto* lines = navigationMesh()) {
                renderer.drawNavigation(*lines, vp);
            }
        }
        const bool showSelectionDebug =
            isGameView_ ? (play_ && play_->active() && preferences_.gameColliders)
                        : (playFrame_ ? preferences_.gameColliders : true);
        if (showSelectionDebug) {
            try {
                drawSelectionDebug(renderer, vp);
            } catch (const std::exception& error) {
                // A malformed collider must not hide the rest of the frame, so
                // this is reported without failing the view.
                if (reportError) {
                    reportError(QString::fromUtf8(error.what()));
                }
            }
        }
        // The selected camera's own view, outside Play.
        cameraPreviewRect_ = {};
        if (!isGameView_ && !playFrame_ && preferences_.cameraPreview && world_.alive(selected_) &&
            world_.has<Camera>(selected_) && world_.has<Transform>(selected_)) {
            try {
                drawCameraPreview(renderer);
            } catch (const std::exception& error) {
                if (reportError) {
                    reportError(QString::fromUtf8(error.what()));
                }
            }
        }
        frameVp_ = vp;
        drawOverlay();
        if (profiler) {
            profiler->add(ProfilePart::Scene,
                          std::chrono::duration<double, std::milli>(FrameProfiler::Clock::now() -
                                                                    paintStarted)
                              .count());
        }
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
    if (ownFrame) {
        profiler->end();
    }
    if (framePainted) {
        framePainted();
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
// Keep viewport axis artwork separate from endpoint construction and hit testing:
// the projected endpoints remain the interaction geometry for both gizmos.
void drawOutlinedAxisArrow(QPainter& painter,
                           QPointF origin,
                           QPointF tip,
                           const QColor& color,
                           qreal strokeWidth,
                           qreal headScale,
                           qreal minHeadLength,
                           qreal maxHeadLength) {
    const QPointF delta = tip - origin;
    const qreal length = std::hypot(delta.x(), delta.y());
    if (length <= 1e-3) {
        return;
    }
    const QPointF direction = delta / length;
    const QPointF perpendicular(-direction.y(), direction.x());
    const qreal headLength =
        std::min(length * .45, std::clamp(length * headScale, minHeadLength, maxHeadLength));
    const QPointF base = tip - direction * headLength;
    QPolygonF head;
    head << tip << base + perpendicular * (headLength * .46)
         << base - perpendicular * (headLength * .46);

    const QColor outline(18, 21, 27, 230);
    painter.save();
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(outline, strokeWidth + 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(origin, base);
    painter.setPen(QPen(color, strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(origin, base);
    painter.setBrush(color);
    painter.setPen(QPen(outline, 1.25));
    painter.drawPolygon(head);
    painter.restore();
}
QPointF orientationWidgetCenter(const QRectF& rect) {
    // Keep the compact axis artwork tucked into the top-right of its larger
    // hit region, matching the classic scene-view orientation indicator.
    return {rect.right() - 44, rect.top() + 44};
}
void drawTransformAxisGizmo(QPainter& painter,
                            QPointF origin,
                            const std::array<QPointF, 3>& ends,
                            const std::array<bool, 3>& visible,
                            const std::array<QColor, 3>& colors,
                            int dragAxis,
                            int hoverAxis) {
    for (int axis = 0; axis < 3; ++axis) {
        if (!visible[size_t(axis)]) {
            continue;
        }
        const QColor color = axis == dragAxis || axis == hoverAxis ? QColor(255, 219, 90)
                                                                   : colors[size_t(axis)];
        drawOutlinedAxisArrow(painter, origin, ends[size_t(axis)], color, 3.4, .18, 8, 19);
    }

    // The outlined center cube remains a direct visual cue for the free-move
    // handle; its clickable area is still owned by handleAt().
    const bool active = dragAxis == 6 || hoverAxis == 6;
    const QRectF cube(origin.x() - 10, origin.y() - 10, 20, 20);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(18, 21, 27, 235), 3));
    painter.drawRect(cube);
    painter.setPen(QPen(active ? QColor(255, 219, 90) : QColor(235, 242, 250, 245), 1.25));
    painter.drawRect(cube.adjusted(1, 1, -1, -1));
}
} // namespace
void QtSceneView::setSelection(Entity entity, const std::vector<Entity>& batch) {
    auto selection = QtSelection::clean(world_, batch);
    if (world_.has<Transform>(entity) &&
        std::find(selection.begin(), selection.end(), entity) == selection.end()) {
        selection = {entity};
    }
    if (!world_.has<Transform>(entity)) {
        entity = {};
        selection.clear();
    }
    if (entity == selected_ && selection == selection_) {
        return;
    }
    cancelManipulation();
    selected_ = entity;
    selection_ = std::move(selection);
    riverPoints_.clear();
    gizmoVisible_.fill(false);
    update();
}
void QtSceneView::selectHits(const std::vector<Entity>& hits, Qt::KeyboardModifiers modifiers) {
    auto selection = selection_;
    if (!(modifiers & (Qt::ControlModifier | Qt::ShiftModifier))) {
        selection.clear();
    }
    for (auto entity : hits) {
        const auto found = std::find(selection.begin(), selection.end(), entity);
        if (found != selection.end()) {
            if (modifiers & Qt::ControlModifier) {
                selection.erase(found);
            }
        } else {
            selection.push_back(entity);
        }
    }
    selection = QtSelection::clean(world_, selection);
    const auto primary = selection.empty() ? Entity{} : selection.back();
    setSelection(primary, selection);
    if (selectionChanged) {
        selectionChanged(primary, selection_);
    }
}
void QtSceneView::selectRectangle(QRectF rectangle, Qt::KeyboardModifiers modifiers) {
    std::vector<Entity> hits;
    world_.eachReadOnly<Transform>([&](Entity entity, const Transform& transform) {
        if (!isActive(world_, entity) || world_.has<TerrainTreeMember>(entity)) {
            return;
        }
        Vec3 low, high;
        if (!bounds(entity, low, high)) {
            return;
        }
        QRectF projected;
        bool first = true;
        // Conservative visible-corner bounds selection; no depth/occlusion test.
        for (int i = 0; i < 8; ++i) {
            QPointF point;
            const Vec3 corner{
                i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
            if (!project(transform.position +
                             rotateVector(transform.rotation, corner * transform.scale),
                         point)) {
                continue;
            }
            if (first) {
                projected = QRectF(point, QSizeF(.01, .01));
                first = false;
            } else {
                projected = projected.united(QRectF(point, QSizeF(.01, .01)));
            }
        }
        if (!first && rectangle.intersects(projected)) {
            hits.push_back(entity);
        }
    });
    selectHits(hits, modifiers);
}
void QtSceneView::cancelManipulation() {
    rightRiverCandidate_ = false;
    rightDragActive_ = false;
    rightRiverOwner_ = {};
    rightRiverPoint_ = -1;
    hoverAxis_ = -1;
    unsetCursor();
    if (lightDragging_) {
        finishLightDrag();
    }
    if (riverDragging_) {
        riverDragging_ = false;
        riverPoint_ = -1;
        if (riverCommit) {
            riverCommit();
        }
    }
    if (terrainEdgeDragging_) {
        finishTerrainEdgeDrag();
    }
    if (marquee_) {
        marquee_ = false;
        dragged_ = true;
        update();
    }
    if (dragAxis_ < 0) {
        return;
    }
    dragAxis_ = -1;
    dragged_ = true;
    restoreDragPoses();
    dragPoses_.clear();
    dragRoots_.clear();
    dragTargets_.clear();
    if (manipulationFinished) {
        manipulationFinished(false);
    }
    update();
}
Renderer& QtSceneView::renderer() {
    return backend_->renderer;
}
bool QtSceneView::withCurrentContext(const std::function<bool(Renderer&)>& work) {
    if (!ready_ || !backend_ || !context() || !context()->isValid()) {
        return false;
    }
    const bool already = QOpenGLContext::currentContext() == context();
    if (!already) {
        makeCurrent();
    }
    bool result = false;
    try {
        result = work(backend_->renderer);
    } catch (...) {
        if (!already) {
            doneCurrent();
        }
        throw;
    }
    if (!already) {
        doneCurrent();
    }
    return result;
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
bool QtSceneView::updateTerrainCursor(QPointF position) {
    if (!terrainPick) {
        return false;
    }
    const auto ray = camera_.rayThrough(float(position.x()) / std::max(1, width()),
                                        float(position.y()) / std::max(1, height()),
                                        float(width()) / std::max(1, height()));
    Vec3 hit;
    const bool found = terrainPick(ray.origin, ray.direction, hit);
    if (found) {
        terrainCursor_ = hit;
        terrainCursorValid_ = true;
    } else {
        terrainCursorValid_ = false;
    }
    return found;
}
bool QtSceneView::buildTerrainEdges() {
    terrainEdgeVisible_.fill(false);
    for (auto& line : terrainEdgeLines_) {
        line.clear();
    }
    const auto* terrain = world_.tryGet<Terrain>(selected_);
    const auto* pose = world_.tryGet<Transform>(selected_);
    terrainEdgeHover_ = -1;
    if (!terrain || !terrain->data || !pose) {
        return false;
    }
    const auto& data = *terrain->data;
    const int last = data.resolution - 1;
    const QPointF mouse = mapFromGlobal(QCursor::pos());
    for (int side = 0; side < 4; ++side) {
        auto& line = terrainEdgeLines_[side];
        for (int index = 0; index < data.resolution; ++index) {
            const int x = side == 1 ? last : side == 3 ? 0 : side == 0 ? index : last - index;
            const int z = side == 0 ? 0 : side == 2 ? last : side == 1 ? index : last - index;
            const Vec3 world =
                pose->position +
                rotateVector(pose->rotation, Terrains::point(data, x, z) * pose->scale);
            QPointF screen;
            if (project(world, screen)) {
                line.append(screen);
            }
        }
        const int middle = (data.resolution - 1) / 2;
        const int x = side == 1 ? last : side == 3 ? 0 : side == 0 ? middle : last - middle;
        const int z = side == 0 ? 0 : side == 2 ? last : side == 1 ? middle : last - middle;
        terrainEdgeWorld_[side] =
            pose->position +
            rotateVector(pose->rotation, Terrains::point(data, x, z) * pose->scale);
        terrainEdgeVisible_[side] = project(terrainEdgeWorld_[side], terrainEdgeHandles_[side]);
        if (terrainEdgeVisible_[side] && std::abs(mouse.x() - terrainEdgeHandles_[side].x()) < 9 &&
            std::abs(mouse.y() - terrainEdgeHandles_[side].y()) < 9) {
            terrainEdgeHover_ = side;
        }
    }
    return true;
}
int QtSceneView::terrainEdgeAt(QPointF position) const {
    for (int side = 0; side < 4; ++side) {
        if (!terrainEdgeVisible_[side]) {
            continue;
        }
        if (std::abs(position.x() - terrainEdgeHandles_[side].x()) < 9 &&
            std::abs(position.y() - terrainEdgeHandles_[side].y()) < 9) {
            return side;
        }
    }
    return -1;
}
void QtSceneView::beginTerrainEdgeDrag(int side) {
    auto* terrain = world_.tryGet<Terrain>(selected_);
    auto* pose = world_.tryGet<Transform>(selected_);
    if (!terrain || !terrain->data || !pose) {
        return;
    }
    const Vec3 localAxis = side == 0   ? Vec3{0, 0, -1}
                           : side == 1 ? Vec3{1, 0, 0}
                           : side == 2 ? Vec3{0, 0, 1}
                                       : Vec3{-1, 0, 0};
    const auto direction = rotateVector(pose->rotation, localAxis * pose->scale);
    terrainEdgeAxisScale_ = std::sqrt(dot(direction, direction));
    if (terrainEdgeAxisScale_ < 1e-6f) {
        return;
    }
    terrainEdgeAxis_ = direction * (1 / terrainEdgeAxisScale_);
    terrainEdgeOrigin_ = terrainEdgeWorld_[side];
    terrainEdgeInitial_ = terrain->data->edges[side];
    terrainEdgeSnapshot_ = terrain->data;
    terrainEdgeSide_ = side;
    terrainEdgeDragging_ = true;
    if (terrainEdgeCommit) {
        terrainEdgeCommit();
    }
}
void QtSceneView::updateTerrainEdgeDrag(QPointF position) {
    auto* terrain = world_.tryGet<Terrain>(selected_);
    if (!terrain || !terrain->data) {
        return;
    }
    const auto ray = camera_.rayThrough(float(position.x()) / std::max(1, width()),
                                        float(position.y()) / std::max(1, height()),
                                        float(width()) / std::max(1, height()));
    const auto delta = terrainEdgeOrigin_ - ray.origin;
    const float parallel = dot(terrainEdgeAxis_, ray.direction), denom = 1 - parallel * parallel;
    if (denom <= 1e-5f) {
        return;
    }
    const float movement = (parallel * dot(delta, ray.direction) - dot(delta, terrainEdgeAxis_)) /
                           denom / terrainEdgeAxisScale_;
    const float next = std::clamp(terrainEdgeInitial_ + movement,
                                  -terrain->data->size / (terrain->data->resolution - 1) + .001f,
                                  10000.f - terrain->data->size);
    if (std::abs(next - terrain->data->edges[terrainEdgeSide_]) > .001f) {
        // Re-evaluate from the gesture snapshot so shrinking then expanding does
        // not permanently delete foliage during the same drag.
        terrain->data = terrainEdgeSnapshot_;
        Terrains::moveEdge(*terrain, terrainEdgeSide_, next);
    }
}
void QtSceneView::finishTerrainEdgeDrag() {
    if (!terrainEdgeDragging_) {
        return;
    }
    terrainEdgeDragging_ = false;
    terrainEdgeSide_ = -1;
    terrainEdgeSnapshot_.reset();
    if (terrainEdgeFinished) {
        terrainEdgeFinished();
    }
}
void QtSceneView::drawRiverOverlay(QPainter& painter) {
    riverPoints_.clear();
    const auto* river = world_.tryGet<River>(selected_);
    const auto* transform = world_.tryGet<Transform>(selected_);
    if (!river || !transform || !river->editCurve || !Environment::valid(*river)) {
        return;
    }
    auto worldPoint = [&](Vec3 local) {
        return transform->position + rotateVector(transform->rotation, local * transform->scale);
    };
    QPolygonF curve;
    for (int i = 0; i <= 128; ++i) {
        QPointF screen;
        if (project(worldPoint(Environment::curve(*river, float(i) / 128.f)), screen)) {
            curve.append(screen);
        }
    }
    if (curve.size() > 1) {
        painter.setPen(QPen(QColor(55, 210, 245, 230), 2));
        painter.drawPolyline(curve);
    }
    for (const auto& local : river->points) {
        QPointF screen;
        if (project(worldPoint(local), screen)) {
            riverPoints_.append(screen);
        }
    }
    painter.setPen(QPen(QColor(20, 30, 40, 220), 1));
    painter.setBrush(QColor(120, 220, 255));
    for (const auto& point : riverPoints_) {
        painter.drawEllipse(point, 5, 5);
    }
}
void QtSceneView::drawLightOverlay(QPainter& painter) {
    lightHandles_.clear();
    lightHandleAxes_.clear();
    lightHandleOrigins_.clear();
    lightHandleFactors_.clear();
    lightHandleCone_.clear();
    const auto* point = world_.tryGet<PointLight>(selected_);
    const auto* spot = world_.tryGet<SpotLight>(selected_);
    const auto* sun = world_.tryGet<DirectionalLight>(selected_);
    const auto* transform = world_.tryGet<Transform>(selected_);
    if ((!point && !spot && !sun) || !transform) {
        return;
    }
    const float range = point ? point->range : spot ? spot->range : 2.f;
    const auto forward = rotateVector(normalize(transform->rotation), {0, 0, -1});
    const auto right = rotateVector(normalize(transform->rotation), {1, 0, 0});
    const auto up = rotateVector(normalize(transform->rotation), {0, 1, 0});
    const float tangent = spot ? std::tan(radians(spot->outerAngle)) : 0.f;
    painter.setPen(QPen(QColor(255, 209, 80, 180), 1.5));
    auto line = [&](Vec3 a, Vec3 b) {
        QPointF from, to;
        if (project(a, from) && project(b, to)) {
            painter.drawLine(from, to);
        }
    };
    auto ring = [&](Vec3 center, Vec3 x, Vec3 y, float radius) {
        QPointF previous;
        bool last = false;
        for (int i = 0; i <= 32; ++i) {
            const float angle = float(i) / 32.f * 6.2831853f;
            QPointF screen;
            if (project(center + (x * std::cos(angle) + y * std::sin(angle)) * radius, screen)) {
                if (last) {
                    painter.drawLine(previous, screen);
                }
                previous = screen;
                last = true;
            } else {
                last = false;
            }
        }
    };
    if (point) {
        ring(transform->position, right, up, range);
        ring(transform->position, right, forward, range);
        ring(transform->position, up, forward, range);
    } else if (spot) {
        const auto center = transform->position + forward * range;
        ring(center, right, up, tangent * range);
        line(transform->position, center + up * (tangent * range));
        line(transform->position, center - up * (tangent * range));
        line(transform->position, center + right * (tangent * range));
        line(transform->position, center - right * (tangent * range));
    } else {
        line(transform->position, transform->position + forward * 2);
    }
    const int count = sun ? 1 : spot ? 2 : 6;
    for (int i = 0; i < count; ++i) {
        Vec3 axis = right, origin = transform->position;
        float factor = 1, value = range;
        if (sun) {
            axis = forward;
            value = 2;
        } else if (spot) {
            if (i == 0) {
                axis = forward + up * tangent;
                factor = std::sqrt(dot(axis, axis));
                axis = axis * (1 / factor);
                value *= factor;
            } else {
                origin = origin + forward * range;
                value = tangent * range;
            }
        } else {
            const Vec3 axes[]{right, up, forward, right * -1.f, up * -1.f, forward * -1.f};
            axis = axes[i];
        }
        QPointF screen;
        if (!project(origin + axis * value, screen)) {
            continue;
        }
        lightHandles_.append(screen);
        lightHandleAxes_.push_back(axis);
        lightHandleOrigins_.push_back(origin);
        lightHandleFactors_.push_back(factor);
        lightHandleCone_.push_back(spot && i == 1 ? 1 : 0);
    }
    const int hovered = lightDragging_ ? lightDrag_ : lightHandleAt(mapFromGlobal(QCursor::pos()));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 209, 80));
    for (qsizetype i = 0; i < lightHandles_.size(); ++i) {
        const qreal radius = hovered == i ? 6 : 4;
        painter.drawEllipse(lightHandles_[i], radius, radius);
    }
    painter.setBrush(Qt::NoBrush);
    // While dragging the list is rebuilt every frame, so keep the index in range.
    if (hovered >= 0 && hovered < qsizetype(lightHandleCone_.size())) {
        const QString hint = sun                                 ? "Drag to aim at world geometry"
                             : lightHandleCone_[size_t(hovered)] ? "Drag cone radius"
                                                                 : "Drag light range";
        const QRectF box(lightHandles_[hovered] + QPointF(14, -26),
                         QSizeF(painter.fontMetrics().horizontalAdvance(hint) + 12, 20));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(20, 30, 40, 215));
        painter.drawRoundedRect(box, 4, 4);
        painter.setPen(Qt::white);
        painter.drawText(box, Qt::AlignCenter, hint);
        painter.setBrush(Qt::NoBrush);
    }
}

int QtSceneView::lightHandleAt(QPointF position) const {
    qsizetype index = -1;
    float nearest = 9.f * 9.f;
    for (qsizetype i = 0; i < lightHandles_.size(); ++i) {
        const auto delta = position - lightHandles_[i];
        const float distance = screenDot(delta, delta);
        if (distance < nearest) {
            nearest = distance;
            index = i;
        }
    }
    return int(index);
}
void QtSceneView::finishLightDrag() {
    lightDragging_ = false;
    lightDrag_ = -1;
    if (manipulationFinished) {
        manipulationFinished(true);
    }
    update();
}
bool QtSceneView::riverPointAt(QPointF position, int& index) const {
    index = -1;
    const auto* river = world_.tryGet<River>(selected_);
    const auto* transform = world_.tryGet<Transform>(selected_);
    if (!river || !transform || !river->editCurve || !Environment::valid(*river)) {
        return false;
    }
    float nearest = 12.f * 12.f;
    for (std::size_t point = 0; point < river->points.size(); ++point) {
        const auto worldPoint = transform->position +
                                rotateVector(transform->rotation,
                                             river->points[point] * transform->scale);
        QPointF screen;
        if (!project(worldPoint, screen)) {
            continue;
        }
        const auto delta = position - screen;
        const float distance = screenDot(delta, delta);
        if (distance < nearest) {
            nearest = distance;
            index = int(point);
        }
    }
    return index >= 0;
}
void QtSceneView::pick(QPointF position, Qt::KeyboardModifiers modifiers) {
    if (!ready_ || !backend_) {
        return;
    }
    const auto ray = camera_.rayThrough(float(position.x()) / std::max(1, width()),
                                        float(position.y()) / std::max(1, height()),
                                        float(width()) / std::max(1, height()));
    float nearest = std::numeric_limits<float>::max();
    AssetManager assets;
    assets.root = assetRoot_;
    Entity result = ScenePicking::pick(world_, assets, ray, nearest, {}, 2);
    // Meshes and terrain use exact geometry above. Keep small box proxies only
    // for non-surface objects such as lights, cameras and empty transforms.
    world_.eachReadOnly<Transform>([&](Entity e, const Transform& transform) {
        if (world_.has<MeshRenderer>(e) || world_.has<Terrain>(e) ||
            world_.has<TerrainTreeMember>(e) || !isActive(world_, e) ||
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
    selectHits(result == Entity{} ? std::vector<Entity>{} : std::vector<Entity>{result}, modifiers);
}
bool QtSceneView::planePoint(QPointF screen, Vec3 origin, Vec3 normal, Vec3& hit) const {
    const auto ray = camera_.rayThrough(float(screen.x()) / std::max(1, width()),
                                        float(screen.y()) / std::max(1, height()),
                                        float(width()) / std::max(1, height()));
    const float denominator = dot(ray.direction, normal);
    if (std::abs(denominator) < 1e-5f) {
        return false;
    }
    const float distance = dot(origin - ray.origin, normal) / denominator;
    if (!std::isfinite(distance) || distance < 0) {
        return false;
    }
    hit = ray.origin + ray.direction * distance;
    return std::isfinite(hit.x) && std::isfinite(hit.y) && std::isfinite(hit.z);
}
void QtSceneView::captureDragPoses() {
    std::map<std::uint32_t, std::vector<Entity>> children;
    auto key = [](Entity e) { return std::uint32_t(e.generation) << 16 | e.index; };
    world_.eachReadOnly<Parent>(
        [&](Entity e, const Parent& parent) { children[key(parent.entity)].push_back(e); });
    std::vector<Entity> nodes = QtSelection::roots(world_, selection_);
    dragRoots_.clear();
    for (auto entity : nodes) {
        dragRoots_.emplace_back(entity, world_.get<Transform>(entity));
    }
    dragTargets_.resize(dragRoots_.size());
    std::set<std::uint32_t> visited;
    std::vector<DragPose> poses;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const auto entity = nodes[i];
        if (!visited.insert(key(entity)).second) {
            continue;
        }
        if (const auto* transform = world_.tryGet<Transform>(entity)) {
            const auto* parent = world_.tryGet<Parent>(entity);
            poses.push_back(
                {entity, *transform, parent ? std::optional<Parent>(*parent) : std::nullopt});
        }
        const auto found = children.find(key(entity));
        if (found != children.end()) {
            nodes.insert(nodes.end(), found->second.begin(), found->second.end());
        }
    }
    dragPoses_ = std::move(poses);
}
void QtSceneView::restoreDragPoses() {
    for (const auto& pose : dragPoses_) {
        if (auto* transform = world_.tryGet<Transform>(pose.entity)) {
            *transform = pose.transform;
        }
        if (pose.parent) {
            if (auto* parent = world_.tryGet<Parent>(pose.entity)) {
                *parent = *pose.parent;
            }
        }
    }
}
Vec3 QtSceneView::arcballVector(QPointF position) const {
    const auto sphere =
        QtViewportMath::arcball(float(position.x() - dragArcballCenter_.x()) / dragArcballRadius_,
                                float(dragArcballCenter_.y() - position.y()) / dragArcballRadius_);
    return dragCameraRight_ * sphere.x + dragCameraUp_ * sphere.y + dragCameraView_ * sphere.z;
}
void QtSceneView::buildHandles() {
    gizmoVisible_.fill(false);
    centerVisible_ = false;
    arcballRadius_ = 0;
    for (auto& ring : rings_) {
        ring.clear();
    }
    for (auto& plane : planes_) {
        plane.clear();
    }
    const auto* transform = world_.tryGet<Transform>(selected_);
    if (!transform || !preferences_.handles || preferences_.handleOpacity <= 0 ||
        !project(transform->position, gizmoOrigin_)) {
        return;
    }
    const auto delta = transform->position - camera_.position();
    gizmoLength_ =
        std::max(.05f,
                 (camera_.orthographic ? camera_.distance : std::sqrt(dot(delta, delta))) *
                     std::tan(camera_.fieldOfView * .5f) * .2f * preferences_.handleSize / 36);
    const float viewExtent = float(std::min(width(), height()));
    const float minimumHandlePixels = std::clamp(viewExtent * .12f, 20.f, 72.f);
    const float maximumHandlePixels =
        std::max(minimumHandlePixels, std::min(180.f, viewExtent * .36f));
    QPointF referenceEdge;
    if (project(transform->position + camera_.right() * gizmoLength_, referenceEdge)) {
        const auto referenceOffset = referenceEdge - gizmoOrigin_;
        const float referenceLength = std::sqrt(screenDot(referenceOffset, referenceOffset));
        if (referenceLength > 1e-4f && std::isfinite(referenceLength)) {
            gizmoLength_ *= std::clamp(referenceLength,
                                       minimumHandlePixels,
                                       maximumHandlePixels) /
                            referenceLength;
        }
    }
    centerVisible_ = true;
    if (tool_ == Tool::Rotate) {
        QPointF edge;
        if (project(transform->position + camera_.right() * gizmoLength_, edge)) {
            const auto radius = edge - gizmoOrigin_;
            arcballRadius_ = std::sqrt(screenDot(radius, radius));
        }
        for (int ring = 0; ring < 4; ++ring) {
            const auto u =
                ring == 3 ? camera_.right() : toolAxis((ring + 1) % 3, transform->rotation);
            const auto v = ring == 3 ? camera_.up() : toolAxis((ring + 2) % 3, transform->rotation);
            // A nearly edge-on rotation plane cannot produce a stable ray hit.
            if (ring < 3 && std::abs(dot(toolAxis(ring, transform->rotation),
                                         normalize(camera_.position() - camera_.target))) < .03f) {
                continue;
            }
            const float radius = gizmoLength_ * (ring == 3 ? 1.2f : 1.f);
            for (int segment = 0; segment <= 64; ++segment) {
                const float angle = 2 * kPi * segment / 64;
                QPointF point;
                if (!project(transform->position +
                                 (u * std::cos(angle) + v * std::sin(angle)) * radius,
                             point)) {
                    rings_[ring].clear();
                    break;
                }
                rings_[ring].push_back(point);
            }
        }
        return;
    }
    const float minimumAxisPixels = std::clamp(viewExtent * .04f, 14.f, 28.f);
    for (int axis = 0; axis < 3; ++axis) {
        const auto direction = toolAxis(axis, transform->rotation);
        auto& end = gizmoEnds_[axis];
        QPointF projectedEnd;
        QPointF offset;
        if (project(transform->position + direction * gizmoLength_, projectedEnd)) {
            offset = projectedEnd - gizmoOrigin_;
        } else {
            offset = {dot(direction, camera_.right()), -dot(direction, camera_.up())};
        }
        if (screenDot(offset, offset) < 1e-6f) {
            const float fallbackAngle = -kPi * .5f + float(axis) * (2 * kPi / 3);
            offset = {std::cos(fallbackAngle), std::sin(fallbackAngle)};
        }
        const auto visibleOffset = QtViewportMath::visibleAxisOffset(float(offset.x()),
                                                                     float(offset.y()),
                                                                     minimumAxisPixels,
                                                                     maximumHandlePixels);
        end = gizmoOrigin_ + QPointF(visibleOffset.x, visibleOffset.y);
        gizmoVisible_[axis] = true;
        if (tool_ != Tool::Move) {
            continue;
        }
        const auto u = toolAxis((axis + 1) % 3, transform->rotation),
                   v = toolAxis((axis + 2) % 3, transform->rotation);
        for (const auto offset :
             {u * .18f + v * .18f, u * .48f + v * .18f, u * .48f + v * .48f, u * .18f + v * .48f}) {
            QPointF point;
            if (!project(transform->position + offset * gizmoLength_, point)) {
                planes_[axis].clear();
                break;
            }
            planes_[axis].push_back(point);
        }
        if (planes_[axis].size() == 4) {
            const auto a = planes_[axis][1] - planes_[axis][0],
                       b = planes_[axis][3] - planes_[axis][0];
            if (std::abs(a.x() * b.y() - a.y() * b.x()) < 25) {
                planes_[axis].clear();
            }
        }
    }
}
int QtSceneView::handleAt(QPointF position) {
    buildHandles();
    if (!centerVisible_) {
        return -1;
    }
    const float hitRadius = std::clamp(preferences_.handleSize * .4f, 12.f, 20.f);
    const float hitRadiusSquared = hitRadius * hitRadius;
    const float centerRadius = std::max(12.f, hitRadius * .8f);
    const auto centerOffset = position - gizmoOrigin_;
    if (tool_ != Tool::Rotate &&
        screenDot(centerOffset, centerOffset) <= centerRadius * centerRadius) {
        return 6;
    }
    if (tool_ == Tool::Rotate) {
        float nearest = hitRadiusSquared;
        int hit = -1;
        for (int ring = 0; ring < 4; ++ring) {
            const auto& points = rings_[size_t(ring)];
            for (qsizetype index = 1; index < points.size(); ++index) {
                const auto& a = points[index - 1];
                const auto& b = points[index];
                const float distance = QtViewportMath::pointSegmentDistanceSquared(
                    float(position.x()), float(position.y()), float(a.x()), float(a.y()),
                    float(b.x()), float(b.y()));
                if (distance <= nearest) {
                    nearest = distance;
                    hit = ring == 3 ? 6 : ring;
                }
            }
        }
        if (hit >= 0) {
            return hit;
        }
        const float arcballRadius = arcballRadius_ * .82f;
        if (arcballRadius > centerRadius &&
            screenDot(centerOffset, centerOffset) <= arcballRadius * arcballRadius) {
            return 7;
        }
        return -1;
    }

    if (tool_ == Tool::Move) {
        float nearestPlane = hitRadiusSquared;
        int planeHit = -1;
        for (int plane = 0; plane < 3; ++plane) {
            const auto& polygon = planes_[size_t(plane)];
            if (polygon.size() < 3) {
                continue;
            }
            float distance = polygon.containsPoint(position, Qt::OddEvenFill)
                                 ? 0.f
                                 : std::numeric_limits<float>::infinity();
            for (qsizetype index = 0; index < polygon.size(); ++index) {
                const auto& a = polygon[index];
                const auto& b = polygon[(index + 1) % polygon.size()];
                distance = std::min(
                    distance,
                    QtViewportMath::pointSegmentDistanceSquared(float(position.x()),
                                                                 float(position.y()),
                                                                 float(a.x()),
                                                                 float(a.y()),
                                                                 float(b.x()),
                                                                 float(b.y())));
            }
            if (distance <= nearestPlane) {
                nearestPlane = distance;
                planeHit = plane + 3;
            }
        }
        if (planeHit >= 0) {
            return planeHit;
        }
    }

    float nearestAxis = hitRadiusSquared;
    int axisHit = -1;
    for (int axis = 0; axis < 3; ++axis) {
        if (!gizmoVisible_[size_t(axis)]) {
            continue;
        }
        const auto direction = gizmoEnds_[size_t(axis)] - gizmoOrigin_;
        const float lengthSquared = screenDot(direction, direction);
        if (!(lengthSquared > 1e-4f)) {
            continue;
        }
        const float along = screenDot(position - gizmoOrigin_, direction) / lengthSquared;
        if (along < .12f || along > 1.25f) {
            continue;
        }
        const float distance = QtViewportMath::pointSegmentDistanceSquared(
            float(position.x()),
            float(position.y()),
            float(gizmoOrigin_.x()),
            float(gizmoOrigin_.y()),
            float(gizmoEnds_[size_t(axis)].x()),
            float(gizmoEnds_[size_t(axis)].y()));
        if (distance <= nearestAxis) {
            nearestAxis = distance;
            axisHit = axis;
        }
    }
    return axisHit;
}
void QtSceneView::drawSelectionDebug(Renderer& renderer, const Mat4& viewProjection) {
    if (playFrame_) {
        // Debug view of the running game: every collider, like the legacy
        // "Show Game Colliders" option.
        world_.each<Transform, Collider>(
            [&](Entity entity, const Transform& transform, const Collider& collider) {
                renderer.drawCollider(
                    transform, effectiveCollider(world_, entity, collider), viewProjection);
            });
        return;
    }
    if (preferences_.allColliders) {
        world_.each<Transform, Collider>([&](Entity entity,
                                             const Transform& transform,
                                             const Collider& collider) {
            if (entity != selected_) {
                renderer.drawCollider(
                    transform, effectiveCollider(world_, entity, collider), viewProjection, .25f);
            }
        });
    }
    if (!world_.alive(selected_) || !world_.has<Transform>(selected_)) {
        return;
    }
    const auto& transform = world_.get<Transform>(selected_);
    if (const auto* vehicle = world_.tryGet<Vehicle>(selected_)) {
        renderer.drawVehicle(transform, *vehicle, viewProjection);
    }
    if (const auto* collider = world_.tryGet<Collider>(selected_)) {
        renderer.drawCollider(
            transform, effectiveCollider(world_, selected_, *collider), viewProjection);
    }
    if (const auto* decal = world_.tryGet<Decal>(selected_)) {
        Collider projector;
        projector.size = {decal->width, decal->height, decal->depth};
        renderer.drawCollider(transform, projector, viewProjection);
    }
    if (const auto* query = world_.tryGet<Raycast>(selected_)) {
        renderer.drawRaycast(transform, *query, viewProjection, preferences_.raycastThickness);
    }
    if (const auto* audio = world_.tryGet<AudioSource>(selected_)) {
        renderer.drawAudioSource(transform, *audio, viewProjection);
    }
    if (const auto* camera = world_.tryGet<Camera>(selected_)) {
        renderer.drawCamera(transform, *camera, viewProjection);
    }
}
void QtSceneView::drawCameraPreview(Renderer& renderer) {
    const auto& pose = world_.get<Transform>(selected_);
    auto camera = world_.get<Camera>(selected_);
    const qreal scale = devicePixelRatioF();
    const int width = std::clamp(int(QWidget::width() * .28f), 160, 480);
    const int height = std::max(1, width * 9 / 16);
    const int pw = std::max(1, qRound(width * scale)), ph = std::max(1, qRound(height * scale));
    camera.aspect = float(pw) / float(ph);
    backend_->cameraSurface.resize(pw, ph);
    // A distinct visibility key keeps the game-camera culling state apart from
    // the editor camera's, as the legacy preview does.
    const auto key =
        (std::uint64_t(selected_.generation) << 32) | selected_.index | (std::uint64_t(1) << 63);
    glBindFramebuffer(GL_FRAMEBUFFER, backend_->cameraSurface.framebuffer);
    renderer.draw(world_,
                  cameraMatrix(pose, camera),
                  pw,
                  ph,
                  cameraEye(pose, camera),
                  0,
                  0,
                  false,
                  world_.tryGet<CameraEffects>(selected_),
                  key);
    // Back to Qt's framebuffer; the corner uses OpenGL's bottom-left origin.
    const int margin = qRound(8 * scale), x = margin, y = margin;
    const GLint target = GLint(defaultFramebufferObject());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, backend_->cameraSurface.framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    glBlitFramebuffer(0, 0, pw, ph, x, y, x + pw, y + ph, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glDisable(GL_SCISSOR_TEST);
    cameraPreviewRect_ = QRectF(8, QWidget::height() - height - 8, width, height);
}
void QtSceneView::drawOverlay() {
    gizmoVisible_.fill(false);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // Frame and caption over the camera picture-in-picture.
    if (!cameraPreviewRect_.isEmpty()) {
        painter.setPen(QPen(QColor(235, 235, 235), 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cameraPreviewRect_.adjusted(-1, -1, 1, 1));
        const QRectF tag(cameraPreviewRect_.left() + 1,
                         cameraPreviewRect_.top() + 1,
                         painter.fontMetrics().horizontalAdvance("Camera preview") + 14,
                         painter.fontMetrics().height() + 4);
        painter.fillRect(tag, QColor(0, 0, 0, 150));
        painter.setPen(QColor(240, 240, 240));
        painter.drawText(tag, Qt::AlignCenter, "Camera preview");
    }
    // Fixed component artwork at the owning component's position; in Play
    // frames only when the Game-view icons are enabled.
    if (preferences_.icons && (!playFrame_ || preferences_.iconsInGame)) {
        gizmoIcons_.draw(world_,
                         frameVp_,
                         painter,
                         QRectF(rect()),
                         preferences_.iconOpacity,
                         preferences_.iconSize);
    }
    if (playFrame_ || isGameView_) {
        return;
    }
    drawOrientation(painter);
    if (terrainStroke && terrainCursorValid_ && terrainRing) {
        QPolygonF ring;
        for (const auto& point : terrainRing(terrainCursor_)) {
            QPointF screen;
            if (project(point, screen)) {
                ring.append(screen);
            }
        }
        if (ring.size() > 1) {
            painter.setPen(QPen(QColor(10, 10, 10, 220), 4));
            painter.drawPolyline(ring);
            painter.setPen(QPen(QColor(255, 210, 65), 2));
            painter.drawPolyline(ring);
        }
    }
    if (buildTerrainEdges()) {
        painter.setPen(QPen(QColor(70, 215, 255, 200), 2));
        for (const auto& line : terrainEdgeLines_) {
            if (line.size() > 1) {
                painter.drawPolyline(line);
            }
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(70, 215, 255, 255));
        for (int side = 0; side < 4; ++side) {
            if (!terrainEdgeVisible_[side]) {
                continue;
            }
            const bool active = side == terrainEdgeSide_ || side == terrainEdgeHover_;
            painter.drawEllipse(terrainEdgeHandles_[side], active ? 6 : 4, active ? 6 : 4);
        }
    }
    drawRiverOverlay(painter);
    drawLightOverlay(painter);
    if (marquee_ && dragged_) {
        painter.setPen(QPen(QColor(125, 195, 255), 1, Qt::DashLine));
        painter.setBrush(QColor(80, 150, 230, 35));
        painter.drawRect(QRectF(press_, previous_).normalized());
        painter.setBrush(Qt::NoBrush);
    }
    const auto* primary = world_.tryGet<Transform>(selected_);
    if (!primary) {
        return;
    }
    for (auto entity : selection_) {
        const auto* transform = world_.tryGet<Transform>(entity);
        if (!transform) {
            continue;
        }
        Vec3 low, high;
        if (!bounds(entity, low, high)) {
            continue;
        }

        std::array<QPointF, 8> corners;
        std::array<bool, 8> visible;
        for (int i = 0; i < 8; ++i) {
            const Vec3 local{
                i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
            visible[i] = project(transform->position +
                                     rotateVector(transform->rotation, local * transform->scale),
                                 corners[i]);
        }
        painter.setPen(
            QPen(entity == selected_ ? QColor(255, 199, 65) : QColor(100, 185, 255), 1.5));
        for (int i = 0; i < 8; ++i) {
            for (int bit : {1, 2, 4}) {
                if (!(i & bit) && visible[i] && visible[i | bit]) {
                    painter.drawLine(corners[i], corners[i | bit]);
                }
            }
        }
    }
    buildHandles();
    if (!centerVisible_) {
        return;
    }
    painter.setOpacity(preferences_.handleOpacity);
    const std::array<QColor, 3> colors{
        QColor(238, 91, 85), QColor(99, 210, 110), QColor(87, 163, 246)};
    if (tool_ == Tool::Rotate) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(dragAxis_ == 7 || hoverAxis_ == 7 ? QColor(255, 219, 90, 75)
                                                           : QColor(170, 195, 225, 25));
        painter.drawEllipse(gizmoOrigin_, arcballRadius_ * .82, arcballRadius_ * .82);
        painter.setBrush(Qt::NoBrush);
        for (int ring = 0; ring < 4; ++ring) {
            const int handle = ring == 3 ? 6 : ring;
            const QColor color = handle == dragAxis_ || handle == hoverAxis_
                                     ? QColor(255, 219, 90)
                                 : ring == 3 ? QColor(225, 230, 240)
                                             : colors[ring];
            painter.setPen(QPen(color.darker(190), 7));
            painter.drawPolyline(rings_[ring]);
            painter.setPen(QPen(color.lighter(130), 3));
            painter.drawPolyline(rings_[ring]);
        }
    } else {
        for (int plane = 0; plane < 3; ++plane) {
            const bool active = dragAxis_ == plane + 3 || hoverAxis_ == plane + 3;
            QColor color = active ? QColor(255, 219, 90) : colors[plane];
            painter.setPen(QPen(color.lighter(150), active ? 2.5 : 1.5));
            color.setAlpha(active ? 150 : 95);
            painter.setBrush(color);
            painter.drawPolygon(planes_[plane]);
        }
        if (tool_ == Tool::Move) {
            drawTransformAxisGizmo(
                painter, gizmoOrigin_, gizmoEnds_, gizmoVisible_, colors, dragAxis_, hoverAxis_);
        } else {
            for (int axis = 0; axis < 3; ++axis) {
                auto& end = gizmoEnds_[axis];
                if (!gizmoVisible_[axis]) {
                    continue;
                }
                const auto color = axis == dragAxis_ || axis == hoverAxis_ ? QColor(255, 219, 90)
                                                                            : colors[axis];
                painter.setPen(QPen(color.darker(190), 8));
                painter.drawLine(gizmoOrigin_, end);
                painter.setPen(QPen(color.lighter(125), 4));
                painter.drawLine(gizmoOrigin_, end);
                QLinearGradient gloss(end - QPointF(0, 6), end + QPointF(0, 6));
                gloss.setColorAt(0, color.lighter(180));
                gloss.setColorAt(.45, color.lighter(120));
                gloss.setColorAt(.55, color);
                gloss.setColorAt(1, color.darker(150));
                painter.setBrush(gloss);
                painter.setPen(QPen(color.darker(180), 1));
                if (tool_ == Tool::Scale) {
                    painter.drawRect(QRectF(end - QPointF(7, 7), QSizeF(14, 14)));
                } else {
                    painter.drawEllipse(end, 7, 7);
                }
                painter.setPen(Qt::white);
                painter.drawText(end + QPointF(8, -8), QString(QChar('X' + axis)));
            }
            QLinearGradient center(gizmoOrigin_ - QPointF(0, 7), gizmoOrigin_ + QPointF(0, 7));
            center.setColorAt(0, Qt::white);
            center.setColorAt(.5, dragAxis_ == 6 || hoverAxis_ == 6 ? QColor(255, 219, 90)
                                                                    : QColor(170, 191, 214));
            center.setColorAt(1, QColor(80, 100, 125));
            painter.setBrush(center);
            painter.setPen(QPen(QColor(40, 55, 75), 1));
            painter.drawRect(QRectF(gizmoOrigin_ - QPointF(6, 6), QSizeF(12, 12)));
        }
    }
    painter.setPen(Qt::white);
    const auto space = space_ == Space::Local ? QString("Local") : QString("World");
    painter.drawText(QPointF(12, 22),
                     tool_ == Tool::Move ? space + " move: axes / planes / view center (W, X)"
                     : tool_ == Tool::Rotate
                         ? space + " rotate: rings / inner arcball / outer view ring (E, X)"
                         : space + " scale: axes / uniform center (R, X)");
}
QRectF QtSceneView::orientationRect() const {
    const float size = std::min(126.f, std::min(float(width()), float(height())));
    return QRectF(float(width()) - size, 0, size, size);
}
std::array<QtSceneView::OrientationEnd, 6> QtSceneView::orientationEnds() const {
    const auto rect = orientationRect();
    const QPointF centre = orientationWidgetCenter(rect);
    const qreal axisLength = std::min(27.0, rect.width() * .21);
    const Vec3 right = camera_.right(), up = camera_.up();
    const Vec3 eye = normalize(camera_.position() - camera_.target);
    std::array<OrientationEnd, 6> ends{};
    int count = 0;
    for (int axis = 0; axis < 3; ++axis) {
        for (int sign : {-1, 1}) {
            Vec3 v{};
            if (axis == 0) {
                v.x = float(sign);
            }
            if (axis == 1) {
                v.y = float(sign);
            }
            if (axis == 2) {
                v.z = float(sign);
            }
            ends[size_t(count++)] = {
                axis,
                sign,
                dot(v, eye),
                QPointF(centre.x() + dot(v, right) * axisLength,
                        centre.y() - dot(v, up) * axisLength)};
        }
    }
    return ends;
}
int QtSceneView::orientationAt(QPointF position) const {
    if (isGameView_) {
        return -1;
    }
    const auto rect = orientationRect();
    const QPointF centre = orientationWidgetCenter(rect);
    if (std::abs(position.x() - centre.x()) <= 9 && std::abs(position.y() - centre.y()) <= 9) {
        return 6;
    }
    const auto ends = orientationEnds();
    int hit = -1;
    float closest = 14 * 14;
    for (int i = 0; i < 6; ++i) {
        const float dx = float(position.x() - ends[size_t(i)].screen.x());
        const float dy = float(position.y() - ends[size_t(i)].screen.y());
        if (dx * dx + dy * dy <= closest) {
            closest = dx * dx + dy * dy;
            hit = i;
        }
    }
    return hit;
}
void QtSceneView::drawOrientation(QPainter& painter) {
    if (width() < 100 || height() < 100) {
        return;
    }
    const auto rect = orientationRect();
    const QPointF centre = orientationWidgetCenter(rect);
    auto ends = orientationEnds();
    std::stable_sort(
        ends.begin(), ends.end(), [](const OrientationEnd& a, const OrientationEnd& b) {
            return a.depth < b.depth;
        });
    const QColor colors[]{QColor(222, 87, 77), QColor(145, 205, 82), QColor(85, 146, 222)};
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(12);
    font.setBold(true);
    painter.setFont(font);
    for (const auto& end : ends) {
        // Positive axes carry the colour and the label; negative ones are grey.
        const QColor color = end.sign > 0 ? colors[size_t(end.axis)] : QColor(190, 190, 190);
        drawOutlinedAxisArrow(painter, centre, end.screen, color, 2.4, .32, 5.5, 10);
        if (end.sign > 0) {
            const QPointF delta = end.screen - centre;
            const qreal length = std::hypot(delta.x(), delta.y());
            if (length > 1e-3) {
                const QString label = end.axis == 0 ? "X" : end.axis == 1 ? "Y" : "Z";
                const QPointF direction = delta / length;
                const auto metrics = painter.fontMetrics();
                const qreal labelWidth = metrics.horizontalAdvance(label);
                const qreal labelOffset = std::max(labelWidth, qreal(metrics.height())) * .5 + 3;
                const QPointF labelCentre = end.screen + direction * labelOffset;
                const QRectF labelRect(labelCentre.x() - labelWidth * .5,
                                       labelCentre.y() - metrics.height() * .5,
                                       labelWidth,
                                       metrics.height());
                painter.setPen(QColor(240, 240, 240));
                painter.drawText(labelRect, Qt::AlignCenter, label);
            }
        }
    }
    const QRectF hub(centre.x() - 5, centre.y() - 5, 10, 10);
    QLinearGradient hubShade(hub.topLeft(), hub.bottomRight());
    hubShade.setColorAt(0, QColor(250, 250, 250));
    hubShade.setColorAt(.5, QColor(182, 187, 194));
    hubShade.setColorAt(1, QColor(104, 110, 118));
    painter.setPen(QPen(QColor(38, 42, 49), 1));
    painter.setBrush(hubShade);
    painter.drawRect(hub);
    painter.setPen(QColor(220, 220, 220));
    painter.drawText(QPointF(centre.x() - 24, rect.y() + rect.height() - 25),
                     camera_.orthographic ? "Ortho" : "Persp");
    painter.restore();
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
    // The orientation widget owns left presses inside its corner; right-drag
    // remains viewport free-look everywhere.
    if (event->button() == Qt::LeftButton && !isGameView_ && !playFrame_ && width() >= 100 &&
        height() >= 100 && orientationRect().contains(event->position())) {
        orientationDrag_ = true;
        orientationDragged_ = false;
        orientationLast_ = press_ = event->position();
        setFocus();
        event->accept();
        return;
    }
    previous_ = press_ = event->position();
    dragged_ = false;
    rightRiverCandidate_ = false;
    rightDragActive_ = false;
    rightRiverOwner_ = {};
    rightRiverPoint_ = -1;
    setFocus();
    if (play_ && play_->active()) {
        if (!playCaptured_) {
            beginPlayCapture();
            event->accept();
            return;
        }
        feedPlayButton(event->button(), true);
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier)) {
        const int index = lightHandleAt(event->position());
        if (index >= 0) {
            lightDragging_ = true;
            lightDrag_ = index;
            lightDragCone_ = lightHandleCone_[size_t(index)] != 0;
            lightDragOrigin_ = lightHandleOrigins_[size_t(index)];
            lightDragAxis_ = lightHandleAxes_[size_t(index)];
            lightDragFactor_ = lightHandleFactors_[size_t(index)];
            if (manipulationStarted) {
                manipulationStarted();
            }
            update();
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::RightButton && !(event->modifiers() & Qt::AltModifier)) {
        const bool overOrientation =
            !isGameView_ && !playFrame_ && width() >= 100 && height() >= 100 &&
            orientationRect().contains(event->position());
        int index = -1;
        auto* river = world_.tryGet<River>(selected_);
        if (!overOrientation && river && river->editCurve && river->points.size() > 2 &&
            riverPointAt(event->position(), index)) {
            // Defer deletion until release so a right-drag that starts on a
            // River handle is still a viewport free-look gesture.
            rightRiverCandidate_ = true;
            rightRiverOwner_ = selected_;
            rightRiverPoint_ = index;
        }
    }
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier) &&
        !(event->modifiers() & Qt::AltModifier)) {
        auto* river = world_.tryGet<River>(selected_);
        auto* transform = world_.tryGet<Transform>(selected_);
        int index = -1;
        if (river && transform && river->editCurve && riverPointAt(event->position(), index) &&
            river->points.size() < 64) {
            const Vec3 anchor =
                transform->position +
                rotateVector(transform->rotation, river->points[size_t(index)] * transform->scale);
            Vec3 hit;
            if (planePoint(
                    event->position(), anchor, normalize(camera_.position() - anchor), hit)) {
                const Quat inverse{-transform->rotation.x,
                                   -transform->rotation.y,
                                   -transform->rotation.z,
                                   transform->rotation.w};
                auto local = rotateVector(inverse, hit - transform->position);
                local = {local.x / transform->scale.x,
                         local.y / transform->scale.y,
                         local.z / transform->scale.z};
                if (Environment::finite(local)) {
                    if (riverCommit) {
                        riverCommit();
                    }
                    river->points.insert(river->points.begin() + index + 1, local);
                    if (riverChanged) {
                        riverChanged();
                    }
                    if (riverCommit) {
                        riverCommit();
                    }
                    update();
                }
            }
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier)) {
        int index = -1;
        auto* river = world_.tryGet<River>(selected_);
        auto* transform = world_.tryGet<Transform>(selected_);
        if (river && transform && river->editCurve && riverPointAt(event->position(), index)) {
            riverDragging_ = true;
            riverPoint_ = index;
            riverAnchor_ =
                transform->position +
                rotateVector(transform->rotation, river->points[size_t(index)] * transform->scale);
            riverNormal_ = normalize(camera_.position() - riverAnchor_);
            if (riverCommit) {
                riverCommit();
            }
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier) &&
        !terrainEdgeDragging_) {
        buildTerrainEdges();
        const int side = terrainEdgeAt(event->position());
        if (side >= 0) {
            beginTerrainEdgeDrag(side);
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier) &&
        !terrainEdgeDragging_ && terrainStroke && updateTerrainCursor(event->position())) {
        terrainDragging_ = true;
        terrainStroke(terrainCursor_, true, event->modifiers() & Qt::ShiftModifier);
        update();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && !(event->modifiers() & Qt::AltModifier) &&
        world_.has<Transform>(selected_)) {
        dragAxis_ = handleAt(press_);
        if (dragAxis_ >= 0) {
            dragOriginal_ = world_.get<Transform>(selected_);
            dragOrigin_ = press_;
            dragLength_ = gizmoLength_;
            dragDirection_ = dragAxis_ < 3 && tool_ != Tool::Rotate
                                 ? gizmoEnds_[dragAxis_] - gizmoOrigin_
                                 : QPointF(75, -75);
            dragAngle_ = 0;
            dragSpace_ = space_ == Space::Local ? normalize(dragOriginal_.rotation) : Quat{};
            dragCameraRight_ = camera_.right();
            dragCameraUp_ = camera_.up();
            dragCameraView_ = normalize(camera_.position() - camera_.target);
            dragArcballRadius_ = std::max(1.f, arcballRadius_);
            dragArcballCenter_ = gizmoOrigin_;
            dragArcballStart_ = arcballVector(press_);
            dragNormal_ = tool_ == Tool::Rotate && dragAxis_ < 3
                              ? toolAxis(dragAxis_, dragOriginal_.rotation)
                          : tool_ == Tool::Move && dragAxis_ >= 3 && dragAxis_ < 6
                              ? toolAxis(dragAxis_ - 3, dragOriginal_.rotation)
                              : normalize(camera_.position() - camera_.target);
            dragPlaneU_ = dragAxis_ >= 3 && dragAxis_ < 6
                              ? toolAxis((dragAxis_ - 2) % 3, dragOriginal_.rotation)
                              : camera_.right();
            dragPlaneV_ = dragAxis_ >= 3 && dragAxis_ < 6
                              ? toolAxis((dragAxis_ - 1) % 3, dragOriginal_.rotation)
                              : camera_.up();
            if ((tool_ == Tool::Rotate && dragAxis_ != 7) ||
                (tool_ == Tool::Move && dragAxis_ >= 3)) {
                if (!planePoint(press_, dragOriginal_.position, dragNormal_, dragAnchor_) ||
                    (tool_ == Tool::Rotate && dot(dragAnchor_ - dragOriginal_.position,
                                                  dragAnchor_ - dragOriginal_.position) < 1e-8f)) {
                    dragAxis_ = -1;
                } else {
                    dragRadial_ = normalize(dragAnchor_ - dragOriginal_.position);
                }
            }
            if (dragAxis_ >= 0) {
                try {
                    captureDragPoses();
                    if (manipulationStarted) {
                        manipulationStarted();
                    }
                } catch (const std::exception& error) {
                    dragAxis_ = -1;
                    dragPoses_.clear();
                    if (reportError) {
                        reportError(QString::fromUtf8(error.what()));
                    }
                }
            }
        }
    }
    marquee_ = dragAxis_ < 0 && event->button() == Qt::LeftButton &&
               !(event->modifiers() & Qt::AltModifier);
    event->accept();
}
void QtSceneView::mouseMoveEvent(QMouseEvent* event) {
    if (orientationDrag_) {
        const QPointF delta = event->position() - orientationLast_;
        camera_.yaw -= float(delta.x()) * .01f;
        camera_.pitch =
            std::clamp(camera_.pitch + float(delta.y()) * .01f, radians(-89.0f), radians(89.0f));
        orientationLast_ = event->position();
        const QPointF moved = event->position() - press_;
        if (!orientationDragged_ &&
            std::hypot(moved.x(), moved.y()) >= QApplication::startDragDistance()) {
            orientationDragged_ = true;
        }
        update();
        event->accept();
        return;
    }
    if (ready_ && !playFrame_) {
        if (event->buttons() == Qt::NoButton) {
            // Hover help for the orientation widget.
            const bool hover = !isGameView_ && orientationRect().contains(event->position());
            if (hover && !orientationHover_) {
                orientationHover_ = true;
                QToolTip::showText(event->globalPosition().toPoint(),
                                   "Drag to orbit; click axes to align; click the centre cube for "
                                   "Ortho/Persp",
                                   this);
            } else if (!hover && orientationHover_) {
                orientationHover_ = false;
                QToolTip::hideText();
            }
        } else if (orientationHover_) {
            orientationHover_ = false;
            QToolTip::hideText();
        }
    }
    if (playCaptured_ && play_) {
        auto& input = play_->input();
        input.dx += float(event->position().x() - playLast_.x());
        input.dy += float(event->position().y() - playLast_.y());
        input.x = float(event->position().x());
        input.y = float(event->position().y());
        playLast_ = event->position();
        const QPointF center = QPointF(width(), height()) * .5;
        if (std::abs(event->position().x() - center.x()) > width() * .3 ||
            std::abs(event->position().y() - center.y()) > height() * .3) {
            QCursor::setPos(mapToGlobal(center.toPoint()));
            playLast_ = center;
        }
        event->accept();
        return;
    }
    const auto delta = event->position() - previous_;
    previous_ = event->position();
    if (screenDot(previous_ - press_, previous_ - press_) > 16) {
        dragged_ = true;
    }
    if (event->buttons() & Qt::RightButton) {
        const auto travel = event->position() - press_;
        if (!rightDragActive_ && screenDot(travel, travel) > 16) {
            rightDragActive_ = true;
            rightRiverCandidate_ = false;
            camera_.look(float(travel.x()), float(travel.y()));
        } else if (rightDragActive_) {
            camera_.look(float(delta.x()), float(delta.y()));
        }
        unsetCursor();
        if (rightDragActive_) {
            update();
        }
        event->accept();
        return;
    }
    if (event->buttons() == Qt::NoButton) {
        const int hoveredLight = lightHandleAt(event->position());
        if (hoveredLight != lightHover_) {
            lightHover_ = hoveredLight;
            update();
        }
        const int hovered = handleAt(event->position());
        if (hovered != hoverAxis_) {
            hoverAxis_ = hovered;
            update();
        }
        if (hovered >= 0 || hoveredLight >= 0) {
            setCursor(Qt::SizeAllCursor);
        } else {
            unsetCursor();
        }
    }
    if (lightDragging_) {
        const auto ray = camera_.rayThrough(float(event->position().x()) / std::max(1, width()),
                                            float(event->position().y()) / std::max(1, height()),
                                            float(width()) / std::max(1, height()));
        bool changed = false;
        auto* transform = world_.tryGet<Transform>(selected_);
        if (world_.has<DirectionalLight>(selected_)) {
            float distance = 10000;
            AssetManager assets;
            assets.root = assetRoot_;
            if (transform && ScenePicking::pick(world_, assets, ray, distance, {}, 2) != Entity{}) {
                const auto delta = ray.origin + ray.direction * distance - transform->position;
                if (dot(delta, delta) > 1e-8f) {
                    const auto d = normalize(delta);
                    transform->rotation =
                        rotationFromEuler({std::asin(std::clamp(d.y, -1.f, 1.f)) * 180 / kPi,
                                           std::atan2(-d.x, -d.z) * 180 / kPi,
                                           0});
                    changed = true;
                }
            }
        } else {
            // Closest point between the mouse ray and the handle's drag line.
            const auto delta = lightDragOrigin_ - ray.origin;
            const float parallel = dot(lightDragAxis_, ray.direction);
            const float denom = 1 - parallel * parallel;
            if (denom > 1e-5f) {
                const float parameter =
                    (parallel * dot(delta, ray.direction) - dot(delta, lightDragAxis_)) / denom;
                if (auto* spot = world_.tryGet<SpotLight>(selected_); spot && lightDragCone_) {
                    spot->outerAngle =
                        std::clamp(std::atan2(std::max(0.f, parameter), spot->range) * 180 / kPi,
                                   spot->innerAngle + .01f,
                                   85.f);
                    changed = true;
                } else if (auto* light = world_.tryGet<PointLight>(selected_)) {
                    light->range = std::clamp(parameter / lightDragFactor_, .1f, 10000.f);
                    changed = true;
                } else if (auto* light = world_.tryGet<SpotLight>(selected_)) {
                    light->range = std::clamp(parameter / lightDragFactor_, .1f, 10000.f);
                    changed = true;
                }
            }
        }
        if (changed && manipulationPreview) {
            manipulationPreview();
        }
        update();
        event->accept();
        return;
    }
    if (riverDragging_) {
        auto* river = world_.tryGet<River>(selected_);
        auto* transform = world_.tryGet<Transform>(selected_);
        Vec3 hit;
        if (river && transform && riverPoint_ >= 0 &&
            planePoint(event->position(), riverAnchor_, riverNormal_, hit)) {
            const Quat inverse{-transform->rotation.x,
                               -transform->rotation.y,
                               -transform->rotation.z,
                               transform->rotation.w};
            auto local = rotateVector(inverse, hit - transform->position);
            local = {local.x / transform->scale.x,
                     local.y / transform->scale.y,
                     local.z / transform->scale.z};
            if (Environment::finite(local)) {
                river->points[size_t(riverPoint_)] = local;
                if (riverChanged) {
                    riverChanged();
                }
            }
        }
        update();
        event->accept();
        return;
    }
    if (terrainEdgeDragging_) {
        updateTerrainEdgeDrag(event->position());
        update();
        event->accept();
        return;
    }
    if (terrainDragging_) {
        if (updateTerrainCursor(event->position())) {
            terrainStroke(terrainCursor_, false, event->modifiers() & Qt::ShiftModifier);
        }
        update();
        event->accept();
        return;
    }
    if (terrainStroke && event->buttons() == Qt::NoButton) {
        updateTerrainCursor(event->position());
        update();
    }
    if (dragAxis_ >= 0) {
        if (!(event->buttons() & Qt::LeftButton)) {
            cancelManipulation();
            return;
        }
        if (!world_.has<Transform>(selected_)) {
            cancelManipulation();
            return;
        }
        const float amount = screenDot(previous_ - dragOrigin_, dragDirection_) /
                             std::max(1.f, screenDot(dragDirection_, dragDirection_));
        const bool snap = event->modifiers() & Qt::ControlModifier;
        Vec3 planeHit;
        if (((tool_ == Tool::Rotate && dragAxis_ != 7) ||
             (tool_ == Tool::Move && dragAxis_ >= 3)) &&
            !planePoint(previous_, dragOriginal_.position, dragNormal_, planeHit)) {
            return;
        }
        if (tool_ == Tool::Rotate && dragAxis_ != 7 &&
            dot(planeHit - dragOriginal_.position, planeHit - dragOriginal_.position) < 1e-8f) {
            return;
        }
        Transform proposed = dragOriginal_;
        auto* transform = &proposed;
        Vec3 ratio{1, 1, 1};
        if (tool_ == Tool::Move) {
            if (dragAxis_ < 3) {
                float distance = amount * dragLength_;
                if (snap) {
                    distance = std::round(distance * 2) / 2;
                }
                const auto movement = rotateVector(dragSpace_, axisVector(dragAxis_)) * distance;
                transform->position = dragOriginal_.position + movement;
            } else {
                const auto offset = planeHit - dragAnchor_;
                float u = dot(offset, dragPlaneU_), v = dot(offset, dragPlaneV_);
                if (snap) {
                    u = std::round(u * 2) / 2;
                    v = std::round(v * 2) / 2;
                }
                auto movement = dragPlaneU_ * u + dragPlaneV_ * v;
                // Limit travel along the requested plane instead of clamping
                // world axes independently (which would leave a view plane).
                float fraction = 1;
                for (int axis = 0; axis < 3; ++axis) {
                    const float value = axisValue(movement, axis),
                                original = axisValue(dragOriginal_.position, axis);
                    if (value > 0) {
                        fraction = std::min(fraction, std::max(0.f, (100000 - original) / value));
                    } else if (value < 0) {
                        fraction = std::min(fraction, std::max(0.f, (-100000 - original) / value));
                    }
                }
                transform->position = dragOriginal_.position + movement * fraction;
            }
        } else if (tool_ == Tool::Rotate && dragAxis_ == 7) {
            auto turn = QtViewportMath::between(dragArcballStart_, arcballVector(previous_));
            if (snap) {
                turn = QtViewportMath::snap(turn, radians(15));
            }
            transform->rotation = composeRotation(turn, dragOriginal_.rotation);
        } else if (tool_ == Tool::Rotate) {
            const auto radial = planeHit - dragOriginal_.position;
            const auto direction = normalize(radial);
            dragAngle_ += std::atan2(dot(dragNormal_, cross(dragRadial_, direction)),
                                     dot(dragRadial_, direction));
            dragRadial_ = direction;
            float angle = dragAngle_;
            if (snap) {
                angle = std::round(angle / radians(15)) * radians(15);
            }
            transform->rotation =
                composeRotation(axisAngle(dragNormal_, angle), dragOriginal_.rotation);
        } else {
            float factor = std::max(.001f, 1 + amount);
            if (snap) {
                factor = std::max(.1f, std::round(factor * 10) / 10);
            }
            if (dragAxis_ == 6) {
                ratio = {factor, factor, factor};
            } else {
                axisValue(ratio, dragAxis_) = factor;
            }
        }
        const auto rotation = normalize(dragOriginal_.rotation);
        const auto inverse = QtViewportMath::inverse(rotation);
        const auto turn = composeRotation(proposed.rotation, inverse);
        const auto scaleInverse = QtViewportMath::inverse(dragSpace_);
        for (std::size_t i = 0; i < dragRoots_.size(); ++i) {
            auto value = dragRoots_[i].second;
            if (tool_ == Tool::Move) {
                value.position = value.position + (proposed.position - dragOriginal_.position);
            } else if (tool_ == Tool::Rotate) {
                value.position = dragOriginal_.position +
                                 rotateVector(turn, value.position - dragOriginal_.position);
                value.rotation = composeRotation(turn, value.rotation);
            } else {
                value.position =
                    dragOriginal_.position +
                    rotateVector(
                        dragSpace_,
                        rotateVector(scaleInverse, value.position - dragOriginal_.position) *
                            ratio);
                value.scale = QtViewportMath::scaledComponents(
                    value.rotation, dragSpace_, ratio, value.scale);
            }
            for (int axis = 0; axis < 3; ++axis) {
                const float position = axisValue(value.position, axis),
                            scale = axisValue(value.scale, axis);
                if (!std::isfinite(position) || !std::isfinite(scale) ||
                    std::abs(position) > 100000 || std::abs(scale) > 100000) {
                    return;
                }
            }
            dragTargets_[i] = value;
        }
        restoreDragPoses();
        for (std::size_t i = 0; i < dragRoots_.size(); ++i) {
            if (auto* target = world_.tryGet<Transform>(dragRoots_[i].first)) {
                *target = dragTargets_[i];
            }
        }
        updateHierarchy(world_);
        if (manipulationPreview) {
            manipulationPreview();
        }
        update();
        event->accept();
        return;
    }
    if (marquee_ && (event->buttons() & Qt::LeftButton) &&
        !(event->modifiers() & Qt::AltModifier)) {
        update();
        event->accept();
        return;
    }
    if ((event->buttons() & Qt::LeftButton) && (event->modifiers() & Qt::AltModifier)) {
        marquee_ = false;
        camera_.yaw -= float(delta.x()) * .005f;
        camera_.pitch =
            std::clamp(camera_.pitch + float(delta.y()) * .005f, radians(-89), radians(89));
    } else if (event->buttons() & Qt::MiddleButton) {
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
    if (orientationDrag_) {
        orientationDrag_ = false;
        // A click (not a drag) aligns to the axis under the pointer or toggles
        // the projection from the centre cube.
        if (!orientationDragged_ && event->button() == Qt::LeftButton) {
            const int hit = orientationAt(event->position());
            if (hit == 6) {
                camera_.orthographic = !camera_.orthographic;
            } else if (hit >= 0) {
                camera_.snapAxis(hit / 2, hit % 2 ? -1 : 1);
            }
        }
        update();
        event->accept();
        return;
    }
    if (playCaptured_ && play_) {
        feedPlayButton(event->button(), false);
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton) {
        const bool click = !rightDragActive_ && !dragged_ &&
                           screenDot(event->position() - press_, event->position() - press_) <= 16;
        const Entity owner = rightRiverOwner_;
        const int point = rightRiverPoint_;
        const bool removePoint = rightRiverCandidate_ && click && owner == selected_;
        rightRiverCandidate_ = false;
        rightDragActive_ = false;
        rightRiverOwner_ = {};
        rightRiverPoint_ = -1;
        if (removePoint) {
            auto* river = world_.tryGet<River>(owner);
            if (river && river->editCurve && river->points.size() > 2 && point >= 0 &&
                size_t(point) < river->points.size()) {
                if (riverCommit) {
                    riverCommit();
                }
                river->points.erase(river->points.begin() + point);
                if (riverChanged) {
                    riverChanged();
                }
                if (riverCommit) {
                    riverCommit();
                }
                update();
            }
        }
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && lightDragging_) {
        finishLightDrag();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && riverDragging_) {
        riverDragging_ = false;
        riverPoint_ = -1;
        if (riverCommit) {
            riverCommit();
        }
        update();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && terrainEdgeDragging_) {
        finishTerrainEdgeDrag();
        update();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && terrainDragging_) {
        terrainDragging_ = false;
        if (terrainReleased) {
            terrainReleased();
        }
        update();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && dragAxis_ >= 0) {
        dragAxis_ = -1;
        dragPoses_.clear();
        dragRoots_.clear();
        dragTargets_.clear();
        updateHierarchy(world_);
        if (manipulationFinished) {
            manipulationFinished(true);
        }
        update();
    } else if (event->button() == Qt::LeftButton && marquee_ && dragged_) {
        marquee_ = false;
        selectRectangle(QRectF(press_, event->position()).normalized(), event->modifiers());
    } else if (event->button() == Qt::LeftButton && !dragged_ &&
               !(event->modifiers() & Qt::AltModifier)) {
        marquee_ = false;
        pick(event->position(), event->modifiers());
    }
    marquee_ = false;
    update();
    event->accept();
}
void QtSceneView::keyPressEvent(QKeyEvent* event) {
    if (play_ && play_->active()) {
        // Play-mode keys feed gameplay; the host's Play/Pause/Stop shortcuts
        // must still reach the menu actions.
        if (event->key() == Qt::Key_F5 || event->key() == Qt::Key_F6 ||
            event->key() == Qt::Key_F7) {
            event->ignore();
            return;
        }
        if (event->key() == Qt::Key_Escape && playCaptured_) {
            endPlayCapture();
            event->accept();
            return;
        }
        feedPlayKey(event->key(), true);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        cancelManipulation();
        event->accept();
        return;
    }
    if (event->modifiers() == Qt::NoModifier && event->key() == Qt::Key_X) {
        setSpace(space_ == Space::World ? Space::Local : Space::World);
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
void QtSceneView::keyReleaseEvent(QKeyEvent* event) {
    if (play_ && play_->active()) {
        if (event->key() == Qt::Key_F5 || event->key() == Qt::Key_F6 ||
            event->key() == Qt::Key_F7) {
            event->ignore();
            return;
        }
        feedPlayKey(event->key(), false);
        event->accept();
        return;
    }
    QOpenGLWidget::keyReleaseEvent(event);
}
void QtSceneView::beginPlayCapture() {
    if (!play_ || !play_->active() || playCaptured_) {
        return;
    }
    playCaptured_ = true;
    playLast_ = QPointF(width(), height()) * .5;
    setCursor(Qt::BlankCursor);
    grabMouse();
    auto& input = play_->input();
    input.mouseLocked = true;
    QCursor::setPos(mapToGlobal(playLast_.toPoint()));
}
void QtSceneView::endPlayCapture() {
    if (!playCaptured_) {
        return;
    }
    playCaptured_ = false;
    releaseMouse();
    setCursor(Qt::ArrowCursor);
    if (play_) {
        play_->input().mouseLocked = false;
    }
}
void QtSceneView::feedPlayButton(Qt::MouseButton button, bool down) {
    const int index = button == Qt::LeftButton     ? 1
                      : button == Qt::RightButton  ? 3
                      : button == Qt::MiddleButton ? 2
                                                   : 0;
    if (!index || !play_) {
        return;
    }
    auto& input = play_->input();
    input.mouse[size_t(index)] = down;
    if (down) {
        input.mousePressed[size_t(index)] = true;
    } else {
        input.mouseReleased[size_t(index)] = true;
    }
}
void QtSceneView::feedPlayKey(int key, bool down) {
    const int code = qtScancode(key);
    if (!code || !play_) {
        return;
    }
    auto& input = play_->input();
    input.keys[size_t(code)] = down;
    if (down) {
        input.pressed[size_t(code)] = true;
    } else {
        input.released[size_t(code)] = true;
    }
}
void QtSceneView::focusOutEvent(QFocusEvent* event) {
    endPlayCapture();
    cancelManipulation();
    orientationDrag_ = false;
    QOpenGLWidget::focusOutEvent(event);
}
void QtSceneView::wheelEvent(QWheelEvent* event) {
    if (manipulating()) {
        event->accept();
        return;
    }
    if (playCaptured_ && play_) {
        auto& input = play_->input();
        input.wheelX += float(event->angleDelta().x()) / 120.f;
        input.wheelY += float(event->angleDelta().y()) / 120.f;
        event->accept();
        return;
    }
    camera_.distance = std::clamp(
        camera_.distance * std::exp(-float(event->angleDelta().y()) * preferences_.zoom / 1200),
        .1f,
        150.f);
    update();
    event->accept();
}
void QtSceneView::focusSelection() {
    cancelManipulation();
    Vec3 low{}, high{};
    bool first = true;
    for (auto entity : selection_) {
        const auto* transform = world_.tryGet<Transform>(entity);
        Vec3 a, b;
        if (!transform || !bounds(entity, a, b)) {
            continue;
        }
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 local{
                corner & 1 ? b.x : a.x, corner & 2 ? b.y : a.y, corner & 4 ? b.z : a.z};
            const auto point =
                transform->position + rotateVector(transform->rotation, local * transform->scale);
            if (first) {
                low = high = point;
                first = false;
            } else {
                low = {
                    std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
                high = {std::max(high.x, point.x),
                        std::max(high.y, point.y),
                        std::max(high.z, point.z)};
            }
        }
    }
    if (!first) {
        const auto extent = (high - low) * .5f;
        camera_.focus((low + high) * .5f,
                      std::sqrt(dot(extent, extent)),
                      float(width()) / std::max(1, height()));
        update();
    }
}
void QtSceneView::focusEntity(Entity entity) {
    cancelManipulation();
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
