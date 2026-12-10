#pragma once
#include "core/components.hpp"
#include "core/profiler.hpp"
#include "editor_qt/editor_preferences.hpp"
#include "editor_qt/gizmo_icons.hpp"
#include "editor_qt/selection.hpp"
#include "editor_qt/viewport_math.hpp"
#include "lighting/shadow_settings.hpp"
#include "rendering/mesh.hpp"
#include "scene/camera.hpp"
#include <QOpenGLWidget>
#include <QPointF>
#include <QPolygonF>
#include <QRect>
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QtPlayMode;
class Renderer;

// Qt owns the context and FBO. The implementation adapts the production renderer
// without exposing GLAD headers to Qt widget consumers.
class QtSceneView final : public QOpenGLWidget {
  public:
    explicit QtSceneView(World& world, QWidget* parent = nullptr);
    ~QtSceneView() override;
    enum class Tool { Move, Rotate, Scale };
    enum class Space { World, Local };
    void setSpace(Space space) {
        cancelManipulation();
        hoverAxis_ = -1;
        space_ = space;
        update();
        if (spaceChanged) {
            spaceChanged(space);
        }
    }
    Space space() const {
        return space_;
    }
    bool manipulating() const {
        return dragAxis_ >= 0 || riverDragging_ || lightDragging_;
    }
    void setPreferences(const QtEditorPreferences& preferences) {
        cancelManipulation();
        hoverAxis_ = -1;
        preferences_ = preferences;
        update();
    }
    bool rendererReady() const {
        return ready_;
    }
    std::uint64_t renderedFrames() const {
        return renderedFrames_;
    }
    std::uint64_t contextInitializations() const {
        return contextInitializations_;
    }
    void setShadowSettings(ShadowSettings settings) {
        shadowSettings_ = settings;
        update();
    }
    void focusEntity(Entity entity);
    void focusSelection();
    void setSelection(Entity entity, const std::vector<Entity>& batch = {});
    void setTool(Tool tool) {
        cancelManipulation();
        hoverAxis_ = -1;
        tool_ = tool;
        update();
    }
    void cancelManipulation();
    std::function<void(Entity, const std::vector<Entity>&)> selectionChanged;
    std::function<void()> manipulationStarted;
    std::function<void()> manipulationPreview;
    std::function<void(bool)> manipulationFinished;
    std::function<void(Tool)> toolChanged;
    std::function<void(Space)> spaceChanged;
    void setAssetRoot(std::filesystem::path root) {
        assetRoot_ = std::move(root);
        update();
    }
    const std::array<MeshHandle, 6>& meshes() const {
        return meshes_;
    }
    // Baking windows need the production renderer's occlusion state.
    Renderer& renderer();
    // Runs `work` on the renderer with this widget's OpenGL context current,
    // for GPU uploads requested outside paintGL (Play level preloads). Returns
    // false while the context does not exist; exceptions from `work` propagate.
    bool withCurrentContext(const std::function<bool(Renderer&)>& work);
    const OrbitCamera& camera() const {
        return camera_;
    }
    void setCamera(const OrbitCamera& camera) {
        camera_ = camera;
        update();
    }
    std::function<void(const QString&)> reportError;
    // Optional navigation debug mesh (world-space line edges) drawn over the
    // scene while editing; nullptr hides it.
    std::function<const MeshData*()> navigationMesh;
    // Optional terrain brush integration. Positions are world-space; the panel
    // owns tool state, applies strokes and provides the projected ring points.
    std::function<bool(Vec3, Vec3, Vec3&)> terrainPick;
    std::function<void(Vec3, bool, bool)> terrainStroke; // hit, press, erase
    std::function<void()> terrainReleased;
    std::function<std::vector<Vec3>(Vec3)> terrainRing;
    // Optional terrain perimeter-edge handles. The view projects the four
    // perimeter rows and drags one edge at a time; the host commits Undo at
    // the start and end of the gesture and refreshes its own panels.
    std::function<void()> terrainEdgeCommit;
    std::function<void()> terrainEdgeFinished;
    // Play mode. When the callback returns true the frame renders from the active
    // game camera instead of the editor orbit camera and authoring overlays are
    // suppressed. The host owns cursor capture through setPlayMode().
    std::function<bool(Mat4&, Vec3&, const CameraEffects**, std::uint64_t&)> playCamera;
    // Optional frame profiler. paintGL attributes the render (with the
    // renderer's nested light/skybox/surface scopes) to "Scene"; outside Play a
    // repaint is a whole frame, while Play frames are opened by the host.
    // framePainted runs after every paint so the host can account the wait until
    // its next frame.
    FrameProfiler* profiler = nullptr;
    std::function<void()> framePainted;
    // River curve editing. The host commits Undo at the start and end of a
    // gesture and marks the document dirty while a point moves.
    std::function<void()> riverCommit;
    std::function<void()> riverChanged;
    void setPlayMode(QtPlayMode* play) {
        play_ = play;
    }
    void setGameView(bool gameView) {
        if (isGameView_ == gameView) {
            return;
        }
        isGameView_ = gameView;
        if (gameView) {
            orientationDrag_ = false;
            orientationHover_ = false;
            hoverAxis_ = -1;
        }
        update();
    }
    void endPlayCapture();
    void beginPlayCapture();
    bool playCursorCaptured() const {
        return playCaptured_;
    }

  protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

  private:
    struct Backend;
    std::unique_ptr<Backend> backend_;
    World& world_;
    std::uint64_t renderedFrames_ = 0, contextInitializations_ = 0;
    OrbitCamera camera_;
    ShadowSettings shadowSettings_;
    QtEditorPreferences preferences_;
    QPointF previous_, press_, gizmoOrigin_;
    std::array<QPointF, 3> gizmoEnds_{};
    std::array<bool, 3> gizmoVisible_{};
    std::array<QPolygonF, 4> rings_{};
    std::array<QPolygonF, 3> planes_{};
    bool centerVisible_ = false;
    int hoverAxis_ = -1;
    float arcballRadius_ = 0, dragArcballRadius_ = 1;
    QPointF dragArcballCenter_;
    Vec3 dragArcballStart_, dragCameraRight_, dragCameraUp_, dragCameraView_;
    Vec3 arcballVector(QPointF position) const;
    Vec3 toolAxis(int index, Quat orientation) const {
        return QtViewportMath::toolAxis(index, orientation, space_ == Space::Local);
    }
    void buildHandles();
    int handleAt(QPointF position);
    bool planePoint(QPointF screen, Vec3 origin, Vec3 normal, Vec3& hit) const;
    struct DragPose {
        Entity entity;
        Transform transform;
        std::optional<Parent> parent;
    };
    std::vector<DragPose> dragPoses_;
    std::vector<std::pair<Entity, Transform>> dragRoots_;
    std::vector<Transform> dragTargets_;
    void captureDragPoses();
    void restoreDragPoses();
    Entity selected_{};
    std::vector<Entity> selection_;
    bool marquee_ = false;
    void selectHits(const std::vector<Entity>& hits, Qt::KeyboardModifiers modifiers);
    void selectRectangle(QRectF rectangle, Qt::KeyboardModifiers modifiers);
    Tool tool_ = Tool::Move;
    Space space_ = Space::World;
    Quat dragSpace_;
    int dragAxis_ = -1;
    Transform dragOriginal_;
    Vec3 dragNormal_, dragPlaneU_, dragPlaneV_, dragAnchor_, dragRadial_;
    float dragAngle_ = 0;
    float gizmoLength_ = 1, dragLength_ = 1;
    QPointF dragOrigin_, dragDirection_;
    bool dragged_ = false;
    bool project(Vec3 world, QPointF& screen) const;
    bool bounds(Entity entity, Vec3& low, Vec3& high) const;
    void pick(QPointF position, Qt::KeyboardModifiers modifiers);
    void drawOverlay();
    // Picture-in-picture of the selected camera (legacy camera preview): its
    // view with its CameraEffects, rendered offscreen and blitted into the
    // viewport's bottom-left corner. Empty when not shown this frame.
    void drawCameraPreview(Renderer& renderer);
    QRectF cameraPreviewRect_;
    // Scene orientation widget in the top-right corner (legacy scene gizmo):
    // axes sorted back to front. Dragging orbits, clicking an axis aligns the
    // view and clicking the centre cube toggles the orthographic editor camera.
    struct OrientationEnd {
        int axis, sign;
        float depth;
        QPointF screen;
    };
    QRectF orientationRect() const;
    std::array<OrientationEnd, 6> orientationEnds() const;
    int orientationAt(QPointF position) const; // -1 none, 0..5 axis end, 6 centre
    void drawOrientation(QPainter& painter);
    bool orientationDrag_ = false, orientationDragged_ = false, orientationHover_ = false;
    QPointF orientationLast_{};
    // Collider, vehicle, decal, raycast, audio and camera overlays for the
    // selected object (and every collider on request), drawn with the renderer.
    void drawSelectionDebug(Renderer& renderer, const Mat4& viewProjection);
    // Component gizmo icons over the frame; frameVp_ is the matrix the
    // current frame was rendered with (editor or game camera).
    QtGizmoIcons gizmoIcons_;
    Mat4 frameVp_{};
    std::filesystem::path assetRoot_;
    std::array<MeshHandle, 6> meshes_{{MeshHandle::make(0, 0),
                                       MeshHandle::make(1, 0),
                                       MeshHandle::make(2, 0),
                                       MeshHandle::make(3, 0),
                                       MeshHandle::make(4, 0),
                                       MeshHandle::make(5, 0)}};
    QMetaObject::Connection contextCleanup_;
    bool ready_ = false;
    bool terrainDragging_ = false, terrainCursorValid_ = false;
    Vec3 terrainCursor_{};
    bool terrainEdgeDragging_ = false;
    int terrainEdgeSide_ = -1, terrainEdgeHover_ = -1;
    float terrainEdgeInitial_ = 0, terrainEdgeAxisScale_ = 1;
    Vec3 terrainEdgeAxis_{}, terrainEdgeOrigin_{};
    std::shared_ptr<Terrains::Data> terrainEdgeSnapshot_;
    std::array<QPolygonF, 4> terrainEdgeLines_{};
    std::array<QPointF, 4> terrainEdgeHandles_{};
    std::array<Vec3, 4> terrainEdgeWorld_{};
    std::array<bool, 4> terrainEdgeVisible_{};
    QtPlayMode* play_ = nullptr;
    bool riverDragging_ = false;
    int riverPoint_ = -1;
    bool rightRiverCandidate_ = false;
    bool rightDragActive_ = false;
    Entity rightRiverOwner_{};
    int rightRiverPoint_ = -1;
    Vec3 riverAnchor_{}, riverNormal_{};
    QVector<QPointF> riverPoints_;
    void drawRiverOverlay(QPainter& painter);
    void drawLightOverlay(QPainter& painter);
    // Range handles for the selected light: the sun aims at geometry, the spot
    // cone handle edits the outer angle, every other handle edits the range.
    int lightHandleAt(QPointF position) const;
    void finishLightDrag();
    QVector<QPointF> lightHandles_;
    std::vector<Vec3> lightHandleAxes_, lightHandleOrigins_;
    std::vector<float> lightHandleFactors_;
    std::vector<char> lightHandleCone_;
    bool lightDragging_ = false, lightDragCone_ = false;
    int lightDrag_ = -1, lightHover_ = -1;
    Vec3 lightDragOrigin_{}, lightDragAxis_{};
    float lightDragFactor_ = 1;
    bool riverPointAt(QPointF position, int& index) const;
    bool playCaptured_ = false, playFrame_ = false, isGameView_ = false;
    QPointF playLast_{};
    void feedPlayButton(Qt::MouseButton button, bool down);
    void feedPlayKey(int key, bool down);
    bool buildTerrainEdges();
    int terrainEdgeAt(QPointF position) const;
    void beginTerrainEdgeDrag(int side);
    void updateTerrainEdgeDrag(QPointF position);
    void finishTerrainEdgeDrag();
    bool updateTerrainCursor(QPointF position);
    void cleanup();
    void fail(const QString& message);
};
