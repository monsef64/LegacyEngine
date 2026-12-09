#pragma once
#include "core/components.hpp"
#include "scene/camera.hpp"
#include <QOpenGLWidget>
#include <QPointF>
#include <array>
#include <filesystem>
#include <functional>
#include <memory>

// Qt owns the context and FBO. The implementation adapts the production renderer
// without exposing GLAD headers to Qt widget consumers.
class QtSceneView final : public QOpenGLWidget {
  public:
    explicit QtSceneView(World& world, QWidget* parent = nullptr);
    ~QtSceneView() override;
    enum class Tool { Move, Rotate, Scale };
    bool rendererReady() const {
        return ready_;
    }
    std::uint64_t renderedFrames() const {
        return renderedFrames_;
    }
    std::uint64_t contextInitializations() const {
        return contextInitializations_;
    }
    void focusEntity(Entity entity);
    void setSelection(Entity entity);
    void setTool(Tool tool) {
        cancelManipulation();
        tool_ = tool;
        update();
    }
    void cancelManipulation();
    std::function<void(Entity)> selectionChanged;
    std::function<void()> manipulationStarted;
    std::function<void()> manipulationPreview;
    std::function<void(bool)> manipulationFinished;
    std::function<void(Tool)> toolChanged;
    void setAssetRoot(std::filesystem::path root) {
        assetRoot_ = std::move(root);
        update();
    }
    const std::array<MeshHandle, 6>& meshes() const {
        return meshes_;
    }
    const OrbitCamera& camera() const {
        return camera_;
    }
    void setCamera(const OrbitCamera& camera) {
        camera_ = camera;
        update();
    }
    std::function<void(const QString&)> reportError;

  protected:
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

  private:
    struct Backend;
    std::unique_ptr<Backend> backend_;
    World& world_;
    std::uint64_t renderedFrames_ = 0, contextInitializations_ = 0;
    OrbitCamera camera_;
    QPointF previous_, press_, gizmoOrigin_;
    std::array<QPointF, 3> gizmoEnds_{};
    std::array<bool, 3> gizmoVisible_{};
    Entity selected_{};
    Tool tool_ = Tool::Move;
    int dragAxis_ = -1;
    Transform dragOriginal_;
    float gizmoLength_ = 1, dragLength_ = 1;
    QPointF dragOrigin_, dragDirection_;
    bool dragged_ = false;
    bool project(Vec3 world, QPointF& screen) const;
    bool bounds(Entity entity, Vec3& low, Vec3& high) const;
    void pick(QPointF position);
    void drawOverlay();
    std::filesystem::path assetRoot_;
    std::array<MeshHandle, 6> meshes_{{MeshHandle::make(0, 0),
                                       MeshHandle::make(1, 0),
                                       MeshHandle::make(2, 0),
                                       MeshHandle::make(3, 0),
                                       MeshHandle::make(4, 0),
                                       MeshHandle::make(5, 0)}};
    QMetaObject::Connection contextCleanup_;
    bool ready_ = false;
    void cleanup();
    void fail(const QString& message);
};
