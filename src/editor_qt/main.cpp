// Experimental Qt editor migration: explicit native document operations.
// GLAD must precede Qt's platform OpenGL headers in this translation unit.
// clang-format off
#include <glad/gl.h>
// clang-format on
#include "animation/animation_component.hpp"
#include "core/resource_budget.hpp"
#include "core/streaming_budget.hpp"
#include "editor/create_objects.hpp"
#include "editor/editor_history.hpp"
#include "editor/fix_project.hpp"
#include "editor/object_forest.hpp"
#include "editor_qt/animation_asset_dialog.hpp"
#include "editor_qt/animation_editor_dialog.hpp"
#include "editor_qt/animator_dialog.hpp"
#include "editor_qt/asset_creation.hpp"
#include "editor_qt/asset_dependencies.hpp"
#include "editor_qt/asset_file_move.hpp"
#include "editor_qt/asset_icons.hpp"
#include "editor_qt/asset_import_dialog.hpp"
#include "editor_qt/asset_remap.hpp"
#include "editor_qt/asset_trash.hpp"
#include "editor_qt/asset_viewers.hpp"
#include "editor_qt/component_panel.hpp"
#include "editor_qt/cubemap_dialog.hpp"
#include "editor_qt/document_viewers.hpp"
#include "editor_qt/game_export_dialog.hpp"
#include "editor_qt/game_window.hpp"
#include "editor_qt/input_settings_dialog.hpp"
#include "editor_qt/levels_panel.hpp"
#include "editor_qt/lightmapping_dialog.hpp"
#include "editor_qt/model_conversion_dialog.hpp"
#include "editor_qt/model_import_settings_dialog.hpp"
#include "editor_qt/navigation_dialog.hpp"
#include "editor_qt/occlusion_dialog.hpp"
#include "editor_qt/particle_panel.hpp"
#include "editor_qt/play_mode.hpp"
#include "editor_qt/profiler_dock.hpp"
#include "editor_qt/registry_settings_dialog.hpp"
#include "editor_qt/render_settings_dialog.hpp"
#include "editor_qt/scene_view.hpp"
#include "editor_qt/script_editor.hpp"
#include "editor_qt/terrain_panel.hpp"
#include "engine_version.hpp"
#include "levels/level_system.hpp"
#include "materials/material_io.hpp"
#include "memory/budget.hpp"
#include "memory/level_root.hpp"
#include "models/model_asset.hpp"
#include "navigation/navigation.hpp"
#include "particles/particle_update.hpp"
#include "platform/process_usage.hpp"
#include "prefabs/prefab.hpp"
#include "project/discord_settings.hpp"
#include "project/project_backup.hpp"
#include "project/project_creation.hpp"
#include "project/project_document.hpp"
#include "project/project_io.hpp"
#include "scene/scene_camera.hpp"
#include "terrain/terrain_renderer.hpp"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QOpenGLContext>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPolygonF>
#include <QPushButton>
#include <QQuaternion>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QStyle>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVector3D>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>

namespace {
// Saved dock layouts carry this number; a layout saved by a build with another
// arrangement is ignored in favour of the default one.
constexpr int layoutVersion = 5;

// Drawn here, so the toolbar needs no icon files: 0 Play, 1 Pause, 2 Stop. The
// colours stay readable on both the light and the dark theme.
QIcon transportIcon(int kind) {
    static const QColor colours[]{QColor(74, 134, 210), QColor(214, 160, 62), QColor(206, 92, 84)};
    QIcon icon;
    for (const int size : {16, 24, 32, 48}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colours[kind]);
        const qreal margin = size * .2, bar = size * .18, top = size * .12, bottom = size * .88;
        if (kind == 0) {
            painter.drawPolygon(QPolygonF{
                QPointF(margin, top), QPointF(size - margin, size * .5), QPointF(margin, bottom)});
        } else if (kind == 1) {
            painter.drawRect(QRectF(margin, top, bar, bottom - top));
            painter.drawRect(QRectF(size - margin - bar, top, bar, bottom - top));
        } else {
            painter.drawRoundedRect(
                QRectF(margin, margin, size - 2 * margin, size - 2 * margin), 2, 2);
        }
        icon.addPixmap(pixmap);
    }
    return icon;
}

// Compact viewport-tool icons use one high-contrast color from the active theme;
// unlike the in-scene gizmo, the toolbar glyphs are not separate world axes.
QIcon sceneToolIcon(int tool, const QColor& axisColor) {
    QIcon icon;
    for (const int size : {16, 24, 32, 48}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal c = size * .5, unit = size / 32.0, r = size * .32;
        painter.setBrush(Qt::NoBrush);
        if (tool == 0) { // Move: three axes ending in arrowheads.
            const QPointF starts[]{{c, c}, {c, c}, {c, c}};
            const QPointF ends[]{{size * .88, c}, {c, size * .12}, {size * .25, size * .75}};
            for (int axis = 0; axis < 3; ++axis) {
                const auto delta = ends[axis] - starts[axis];
                const qreal length = std::hypot(delta.x(), delta.y());
                const QPointF direction(delta.x() / length, delta.y() / length);
                const QPointF normal(-direction.y(), direction.x());
                painter.setPen(QPen(axisColor, std::max(1.4, 2.7 * unit), Qt::SolidLine,
                                    Qt::RoundCap, Qt::RoundJoin));
                const QPointF tip = ends[axis];
                const QPointF base = tip - direction * (5.5 * unit);
                painter.drawLine(starts[axis], base);
                painter.setBrush(axisColor);
                painter.drawPolygon(QPolygonF{tip,
                                              base + normal * (2.8 * unit),
                                              base - normal * (2.8 * unit)});
                painter.setBrush(Qt::NoBrush);
            }
            painter.setPen(QPen(QColor(245, 245, 245), std::max(1.2, 1.8 * unit)));
            painter.setBrush(QColor(70, 76, 86));
            painter.drawEllipse(QPointF(c, c), 2.7 * unit, 2.7 * unit);
        } else if (tool == 1) { // Rotate: three arcs around a pivot.
            for (int axis = 0; axis < 3; ++axis) {
                painter.setPen(QPen(axisColor, std::max(1.5, 3.0 * unit), Qt::SolidLine,
                                    Qt::RoundCap, Qt::RoundJoin));
                const int start = 30 * 16 + axis * 120 * 16;
                painter.drawArc(QRectF(c - r, c - r, 2 * r, 2 * r), start, 84 * 16);
            }
            painter.setPen(QPen(QColor(238, 241, 247), std::max(1.2, 1.7 * unit)));
            painter.setBrush(QColor(70, 76, 86));
            painter.drawEllipse(QPointF(c, c), 2.7 * unit, 2.7 * unit);
        } else { // Scale: axes with square end handles.
            const QPointF starts[]{{c, c}, {c, c}, {c, c}};
            const QPointF ends[]{{size * .88, c}, {c, size * .12}, {size * .25, size * .75}};
            for (int axis = 0; axis < 3; ++axis) {
                painter.setPen(QPen(axisColor, std::max(1.4, 2.5 * unit), Qt::SolidLine,
                                    Qt::SquareCap, Qt::MiterJoin));
                painter.drawLine(starts[axis], ends[axis]);
                painter.setPen(Qt::NoPen);
                painter.setBrush(axisColor);
                const qreal handle = 4.2 * unit;
                painter.drawRect(QRectF(ends[axis].x() - handle * .5,
                                        ends[axis].y() - handle * .5,
                                        handle,
                                        handle));
            }
            painter.setPen(QPen(QColor(238, 241, 247), std::max(1.2, 1.7 * unit)));
            painter.setBrush(QColor(70, 76, 86));
            painter.drawEllipse(QPointF(c, c), 2.7 * unit, 2.7 * unit);
        }
        icon.addPixmap(pixmap);
    }
    return icon;
}

class QtEditor final : public QMainWindow {
    World world_;
    Entity selected_{};
    std::vector<Entity> selection_;
    bool selectionUpdateQueued_ = false;
    std::unique_ptr<EditorHistory> history_;
    std::filesystem::path file_, assetRoot_, projectFile_;
    ObjectForests::Clipboard clipboard_;
    QtAssetTrash assetTrash_;
    RenderingSettings rendering_;
    QtEditorPreferences preferences_;
    std::string themeErrors_;
    QElapsedTimer autosaveClock_;
    std::string source_, savedSignature_;
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    QAction* detachParentAction_ = nullptr;
    QtSceneView* scene_ = nullptr;
    // Detached Play window (Game -> Separate Game window); it exists only
    // while Play runs, and its view then renders the game.
    QtGameWindow* gameWindow_ = nullptr;
    // The Game tab beside the Scene view. While editing it previews the active
    // game camera; while Play is routed to it, it shows the game.
    QtSceneView* gameView_ = nullptr;
    // True while a game view (the tab's or the detached window's) renders Play
    // instead of the editor viewport.
    bool gameOwnsPlay_ = false;
    // The centre of the window holds the Scene and Game tabs. gameHint_ is the
    // Game tab's message while editing; then the Game view ignores input.
    QTabWidget* center_ = nullptr;
    QWidget* gamePage_ = nullptr;
    QLabel* gameHint_ = nullptr;
    int tabBeforePlay_ = 0;
    QTreeWidget* hierarchy_ = nullptr;
    QLineEdit* name_ = nullptr;
    QWidget* inspector_ = nullptr;
    QWidget* objectInspector_ = nullptr;
    QtComponentStack* components_ = nullptr;
    QtLevelsPanel* levels_ = nullptr;
    QtTerrainPanel* terrainPanel_ = nullptr;
    QtPlayMode play_;
    Navigation::System navigation_;
    FrameProfiler profiler_;
    QtProfilerDock* profilerDock_ = nullptr;
    ProcessUsage processUsage_;
    // Profiler frame boundaries: the Play timer opens frames, paints attribute
    // the render and everything after a paint until the next tick is the wait.
    FrameProfiler::Clock::time_point paintEnded_{}, playTick_{};
    QTimer* playTimer_ = nullptr;
    QElapsedTimer playClock_;
    QAction *playAction_ = nullptr, *pauseAction_ = nullptr, *stopAction_ = nullptr;
    std::array<QAction*, 3> sceneToolActions_{};
    QColor sceneToolIconColor_ = QtThemes::light().text;
    // Where Play shows the game.
    enum class PlayTarget { GameTab, Viewport, SeparateWindow };
    PlayTarget playTarget_ = PlayTarget::GameTab;
    QActionGroup* playTargets_ = nullptr;
    QAction* showNavmesh_ = nullptr;
    // Prefab mode (the legacy "Prefab Window"): prefabLevel_ parks the level
    // while world_ holds only the prefab being edited.
    std::unique_ptr<World> prefabLevel_;
    std::string editingPrefab_, prefabSavedSignature_;
    Entity prefabLevelSelection_{};
    std::vector<Entity> prefabLevelSelectionBatch_;
    OrbitCamera prefabLevelCamera_;
    std::unique_ptr<EditorHistory> prefabHistory_;
    QAction *saveAction_ = nullptr, *exitPrefabAction_ = nullptr;
    std::vector<QAction*> projectActions_; // Unavailable while editing a prefab.
    // Preview transport for the selected particle emitter; previewTimer_ steps
    // that system while Play is not running (the legacy "Particle Effect" panel).
    QtParticlePanel* particlePanel_ = nullptr;
    QTimer* previewTimer_ = nullptr;
    QElapsedTimer previewClock_;
    // View -> Show FPS: frame rate of the viewport repaints in the status bar.
    QLabel* fpsLabel_ = nullptr;
    QTimer* fpsTimer_ = nullptr;
    std::uint64_t fpsFrames_ = 0;
    QElapsedTimer fpsClock_;
    QString lastPlayError_;
    QPlainTextEdit* console_ = nullptr;
    QFileSystemModel* files_ = nullptr;
    // The Project panel: its folder tree and the contents of the folder chosen
    // there browse the same file model; the search field filters the contents.
    QTreeView* projectTree_ = nullptr;
    QListView* assets_ = nullptr;
    QLabel* assetPath_ = nullptr;
    QLineEdit* assetSearch_ = nullptr;
    QToolButton* assetUp_ = nullptr;
    std::array<QDoubleSpinBox*, 9> transform_{};
    bool refreshing_ = false, dirty_ = false;
    // The default arrangement, kept as the window was built: "Reset layout"
    // returns to it. layoutRestored_ tells whether the user's own arrangement
    // replaced it; shown_ applies the default panel sizes at the first show.
    QByteArray defaultLayout_;
    bool layoutRestored_ = false, shown_ = false;
    // `scroll` wraps form panels in a scroll area: they scroll instead of
    // forcing a large minimum size on their dock, so the window stays resizable.
    QDockWidget* dock(const QString& title,
                      const QString& id,
                      QWidget* child,
                      Qt::DockWidgetArea area,
                      bool scroll = false) {
        auto* panel = new QDockWidget(title, this);
        panel->setObjectName(id);
        if (scroll) {
            auto* scroller = new QScrollArea;
            // The scroll area takes the keyboard focus, so it is named.
            scroller->setAccessibleName(title);
            scroller->setWidgetResizable(true);
            scroller->setFrameShape(QFrame::NoFrame);
            scroller->setWidget(child);
            panel->setWidget(scroller);
        } else {
            panel->setWidget(child);
        }
        addDockWidget(area, panel);
        return panel;
    }
    // Both asset panels follow the same folder tree.
    void setAssetRoot(const QString& folder) {
        const auto root = files_->setRootPath(folder);
        projectTree_->setRootIndex(root);
        projectTree_->expand(root);
        browseAsset(root);
    }
    // Shows a folder's contents next to the Project tree and selects the folder
    // there. Given a file, it only opens the file's folder.
    // Opens an item of the Project panel's contents, as a double-click or
    // Enter does: a folder shows its contents, a file opens in its viewer or
    // editor.
    void openAssetItem(const QModelIndex& index) {
        if (files_->isDir(index)) {
            browseAsset(index);
        } else {
            openAsset(index);
        }
    }
    void browseAsset(const QModelIndex& index) {
        const bool folder = files_->isDir(index);
        const QModelIndex target = folder ? index : index.parent();
        if (!target.isValid()) {
            return;
        }
        assets_->setRootIndex(target);
        filterAssets();
        if (folder) {
            projectTree_->setCurrentIndex(target);
            projectTree_->scrollTo(target);
        }
        const auto root = projectTree_->rootIndex();
        const auto path = files_->filePath(target);
        // Inside the tree, "Assets / Scenes"; anything else is shown in full.
        const auto relative =
            root.isValid() ? QDir(files_->filePath(root)).relativeFilePath(path) : QString();
        assetPath_->setText(relative.isEmpty() || relative.startsWith("..")
                                ? path
                                : files_->fileName(root) + " / " + relative);
        assetPath_->setToolTip(path);
        assetUp_->setEnabled(target != root && target.parent().isValid());
    }
    // The Project search: the rows of the current folder whose names do not
    // contain the text are hidden. They keep their model indexes, so the asset
    // commands are unaffected.
    void filterAssets() {
        const auto wanted = assetSearch_->text();
        const auto root = assets_->rootIndex();
        for (int row = 0; row < files_->rowCount(root); ++row) {
            const auto index = files_->index(row, 0, root);
            assets_->setRowHidden(row,
                                  !wanted.isEmpty() && !files_->fileName(index).contains(
                                                           wanted, Qt::CaseInsensitive));
        }
    }
    // Selects an asset in the Assets panel, opening its folder first.
    void revealAsset(const QModelIndex& index) {
        if (!index.isValid()) {
            return;
        }
        browseAsset(index);
        if (!files_->isDir(index)) {
            assets_->setCurrentIndex(index);
        }
    }
    void log(const QString& text) {
        console_->appendPlainText(text);
        statusBar()->showMessage(text, 6000);
    }
    void openLink(const QUrl& link) {
        if (!QDesktopServices::openUrl(link)) {
            log("Cannot open link: " + link.toString());
        }
    }
    // The built manual next to the executable or the engine data, then the
    // documentation sources on GitHub, like the legacy Help menu.
    void openManual(const QString& page, const QString& source) {
        const auto executable =
            std::filesystem::u8path(QCoreApplication::applicationDirPath().toStdString());
        const std::array<std::filesystem::path, 5> roots{executable / "docs",
                                                         engineDataRoot / "docs",
                                                         executable / "../share/legacyengine/docs",
                                                         std::filesystem::current_path() /
                                                             "build/docs",
                                                         std::filesystem::current_path() / "docs"};
        const auto pagePath = std::filesystem::path(page.toStdU16String());
        for (const auto& root : roots) {
            if (std::filesystem::is_regular_file(root / pagePath)) {
                openLink(
                    QUrl::fromLocalFile(QString::fromStdU16String((root / pagePath).u16string())));
                return;
            }
        }
        openLink(QUrl("https://github.com/monsef64/LegacyEngine/blob/main/docs/" + source));
    }
    // Dirty state of the document being edited: the level, or the prefab in
    // prefab mode.
    bool documentDirty() {
        return editingPrefab_.empty()
                   ? projectContentState(world_, source_, scene_->camera()) != savedSignature_
                   : sceneSignature(world_) != prefabSavedSignature_;
    }
    void edited() {
        if (history_) {
            history_->commit(world_, selected_);
        }
        dirty_ = documentDirty();
        updateTitle();
        updateViews();
    }
    // Repaints the views that show the scene: the Scene view, and unless it
    // shows the game, the Game tab's preview. A hidden view ignores the request.
    void updateViews() {
        if (scene_) {
            scene_->update();
        }
        if (gameView_ && !gameOwnsPlay_) {
            if (activeCamera(world_) == Entity{}) {
                gameView_->setCamera(scene_->camera()); // No game camera in this scene.
            }
            updateGameHint();
            gameView_->update();
        }
    }
    // The Game tab's edit-time message depends on the scene having a Camera.
    void updateGameHint() {
        if (!gameHint_) {
            return;
        }
        const QString text =
            activeCamera(world_) != Entity{}
                ? "Game view: what the active Camera shows. Press Play (F5) to play the game here."
                : "Game view: this level has no Camera, so it shows the Level view's camera. Add a "
                  "Camera to an object to preview the game's view. Play (F5) runs the game here.";
        if (gameHint_->text() != text) {
            gameHint_->setText(text);
        }
    }
    void startPlay() {
        if (play_.active() || !requireEditScene("Play")) {
            return;
        }
        if (!play_.start(world_)) {
            log(QString::fromUtf8(("Play failed: " + play_.error()).c_str()));
            return;
        }
        updateEditActionState();
        lastPlayError_.clear();
        updateParticlePreview(); // Stops the edit-time particle preview.
        routePlay();
        playClock_.start();
        playTimer_->start();
        playAction_->setEnabled(false);
        pauseAction_->setEnabled(true);
        stopAction_->setEnabled(true);
        pauseAction_->setText("Pause");
        log("Play: runtime started in the Qt editor (Esc releases the gameplay cursor).");
        scene_->update();
    }
    void togglePause() {
        if (!play_.active()) {
            return;
        }
        play_.pause();
        pauseAction_->setText(play_.playing() ? "Pause" : "Resume");
        scene_->update();
        if (auto* view = playView(); view != scene_) {
            view->update();
        }
    }
    // The view that renders the running game: the detached window's view, the
    // Game tab's view, or else the editor viewport.
    QtSceneView* playView() const {
        if (gameWindow_) {
            return gameWindow_->view();
        }
        return gameOwnsPlay_ && gameView_ ? gameView_ : scene_;
    }
    // Game views show the active game camera, also while editing (the Game tab
    // previews what the game will show). False keeps the view's own camera,
    // which updateViews() then keeps equal to the Scene view's.
    bool gameCamera(Mat4& vp, Vec3& eye, const CameraEffects** effects, std::uint64_t& key) {
        const auto entity = activeCamera(world_);
        if (entity == Entity{} || !world_.has<Camera>(entity) || !world_.has<Transform>(entity)) {
            return false;
        }
        const auto& camera = world_.get<Camera>(entity);
        const auto pose = recoilCameraPose(world_, entity, world_.get<Transform>(entity));
        vp = cameraMatrix(pose, camera);
        eye = cameraEye(pose, camera);
        *effects = world_.tryGet<CameraEffects>(entity);
        key = (std::uint64_t(entity.generation) << 32) | entity.index;
        return true;
    }
    // A game view shows the game as it looks while it plays: none of the
    // editor's grid, handles or object icons (the legacy Game window's setup).
    QtEditorPreferences gamePreferences() const {
        auto preferences = preferences_;
        preferences.handles = false;
        preferences.grid.visible = false;
        preferences.icons = false;
        return preferences;
    }
    void configureGameView(QtSceneView& view) {
        view.setGameView(true);
        view.setPreferences(gamePreferences());
        view.setAssetRoot(assetRoot_);
        view.setShadowSettings(rendering_.shadows);
        view.playCamera =
            [this](Mat4& vp, Vec3& eye, const CameraEffects** effects, std::uint64_t& key) {
                return gameCamera(vp, eye, effects, key);
            };
        view.reportError = [this](const QString& error) { log("Game view: " + error); };
    }
    // Hands Play (input, game camera, profiler) to a game view and takes it
    // away from the editor viewport.
    void attachPlayView(QtSceneView& view) {
        scene_->setPlayMode(nullptr);
        scene_->profiler = nullptr;
        scene_->framePainted = nullptr;
        view.setPlayMode(&play_);
        view.profiler = &profiler_;
        view.framePainted = [this] { paintEnded_ = FrameProfiler::Clock::now(); };
        gameOwnsPlay_ = true;
    }
    // Gives Play back to the editor viewport.
    void detachPlayView(QtSceneView& view) {
        view.endPlayCapture();
        view.setPlayMode(nullptr);
        view.profiler = nullptr;
        view.framePainted = nullptr;
        gameOwnsPlay_ = false;
        if (gameHint_) {
            gameHint_->show();
        }
        if (scene_) {
            scene_->setPlayMode(&play_);
            scene_->profiler = &profiler_;
            scene_->framePainted = [this] { paintEnded_ = FrameProfiler::Clock::now(); };
        }
    }
    // The detached Game window takes over the game camera, gameplay input and
    // the frame accounting; the editor viewport keeps its editing controls.
    void openGameWindow() {
        if (gameWindow_ || !scene_) {
            return;
        }
        auto* window = new QtGameWindow(world_, this);
        gameWindow_ = window;
        configureGameView(*window->view());
        attachPlayView(*window->view());
        window->closeRequested = [this] { stopPlay(); };
        window->playKey = [this](int action) {
            // The main window's menu shortcuts do not reach another window.
            (action == 0 ? playAction_ : action == 1 ? pauseAction_ : stopAction_)->trigger();
        };
        window->show();
        log("Play: the game runs in the separate Game window; the editor viewport keeps its "
            "editing controls.");
    }
    void closeGameWindow() {
        if (!gameWindow_) {
            return;
        }
        auto* window = gameWindow_;
        gameWindow_ = nullptr;
        detachPlayView(*window->view());
        window->view()->playCamera = {};
        window->hide();
        window->deleteLater(); // Never delete a widget from its own close event.
    }
    // Shows the running game where the Game menu says: in the Game tab, in the
    // editor viewport (the legacy editor's default) or in a detached window.
    void routePlay() {
        if (playTarget_ == PlayTarget::Viewport) {
            if (gameWindow_) {
                closeGameWindow(); // Play continues in the viewport.
            } else if (gameOwnsPlay_) {
                detachPlayView(*gameView_);
            }
            center_->setCurrentWidget(scene_);
            return;
        }
        if (gameWindow_) {
            closeGameWindow();
        }
        if (playTarget_ == PlayTarget::SeparateWindow) {
            openGameWindow();
            return;
        }
        if (!gameOwnsPlay_) {
            attachPlayView(*gameView_);
        }
        tabBeforePlay_ = center_->currentIndex();
        gameHint_->hide();
        center_->setCurrentWidget(gamePage_);
    }
    // Chosen before Play or while it runs; the switch takes effect at once.
    void setPlayTarget(PlayTarget target) {
        playTarget_ = target;
        QSettings().setValue("play/target", int(target));
        if (play_.active()) {
            routePlay();
        }
    }
    void stopPlay() {
        if (!play_.active()) {
            return;
        }
        if (profiler_.recording) {
            profiler_.end(); // Do not carry a half-open frame into the next session.
        }
        closeGameWindow(); // While Play is still active, so the view releases the cursor.
        if (gameOwnsPlay_) {
            detachPlayView(*gameView_);
        }
        scene_->endPlayCapture();
        play_.stop(world_);
        updateEditActionState();
        playTimer_->stop();
        playAction_->setEnabled(true);
        pauseAction_->setEnabled(false);
        stopAction_->setEnabled(false);
        pauseAction_->setText("Pause");
        log("Play: stopped; the level was restored from the Play snapshot.");
        updateParticlePreview();
        center_->setCurrentIndex(tabBeforePlay_); // Back to the tab Play started from.
        updateViews();
    }
    // A script requested a level change (loadLevel, unloadLevel, next or
    // previous). The prepared level replaces the Play scene; Stop still restores
    // the editor's snapshot and the transition is never written to disk.
    void enterPlayLevel(LevelSystem::Transition&& transition) {
        const QString name = QString::fromStdString(transition.name);
        scene_->cancelManipulation();
        selected_ = {};
        selection_.clear();
        world_.adopt(std::move(transition.level->world));
        history_ = std::make_unique<EditorHistory>(world_);
        updateTitle();
        scene_->setSelection({}, {});
        if (!components_->hasPendingDraft()) {
            refreshInspector();
        }
        play_.enterLevel(world_, transition);
        log(name.isEmpty() ? "Play: unloaded the current level."
                           : "Play: entered level '" + name + "'.");
    }
    // The active game camera for Play in the editor viewport; false keeps the
    // editor orbit camera.
    bool playCamera(Mat4& vp, Vec3& eye, const CameraEffects** effects, std::uint64_t& key) {
        return play_.playing() && gameCamera(vp, eye, effects, key);
    }
    void playFrame() {
        if (!play_.active()) {
            playTimer_->stop();
            return;
        }
        if (profiler_.recording) {
            // Everything since the last paint (or tick) was waiting for this frame.
            const auto reference = paintEnded_ > playTick_ ? paintEnded_ : playTick_;
            profiler_.add(
                ProfilePart::Present,
                std::chrono::duration<double, std::milli>(FrameProfiler::Clock::now() - reference)
                    .count());
            profiler_.end();
        }
        playTick_ = FrameProfiler::Clock::now();
        profiler_.begin(true);
        if (auto transition = play_.pollLevel()) {
            enterPlayLevel(std::move(*transition));
            // The new level's first frame must not inherit the load time.
            playClock_.start();
        }
        if (auto failure = play_.takeLevelFailure()) {
            log("Play: level '" + QString::fromStdString(failure->name) +
                "' did not load: " + QString::fromUtf8(failure->error.c_str()));
        }
        if (play_.error() != lastPlayError_.toStdString()) {
            lastPlayError_ = QString::fromUtf8(play_.error().c_str());
            if (!lastPlayError_.isEmpty()) {
                log(lastPlayError_);
            }
        }
        profiler_.checkpoint(ProfilePart::Events);
        const float seconds = playClock_.isValid() ? float(playClock_.nsecsElapsed()) / 1e9f : 0.f;
        playClock_.start();
        const bool mousePressed = play_.input().mousePressed[1];
        const bool mouseReleased = play_.input().mouseReleased[1];
        const bool captured = scene_->playCursorCaptured();
        play_.step(world_, seconds);
        if (play_.playing()) {
            // Scripts receive the entity under the gameplay cursor (centre of the
            // view while captured) and the left button edges for that frame.
            const float u = captured ? .5f : -1.f, v = captured ? .5f : -1.f;
            play_.scripting().postMouse(scriptMousePick(world_, play_.physics(), u, v, captured),
                                        mousePressed,
                                        mouseReleased);
            navigation_.update(world_, seconds);
        }
        // Whatever the nested scopes did not cover belongs to the game step.
        profiler_.checkpoint(ProfilePart::Game);
        updateViews();
        if (auto* view = playView(); view != scene_) {
            view->update();
        }
    }
    // Process, GPU and memory figures for the Profiler dock.
    void sampleProfiler(QtProfilerDock::Snapshot& snapshot) {
        processUsage_.sample();
        snapshot.cpuAvailable = processUsage_.cpuAvailable;
        snapshot.cpuPercent = processUsage_.cpuPercent;
        snapshot.memoryAvailable = processUsage_.memoryAvailable;
        snapshot.residentBytes = processUsage_.residentBytes;
        scene_->withCurrentContext([&](Renderer&) {
            auto* context = QOpenGLContext::currentContext();
            if (context && context->hasExtension(QByteArrayLiteral("GL_NVX_gpu_memory_info"))) {
                GLint total = 0, available = 0;
                glGetIntegerv(0x9048, &total);     // TOTAL_AVAILABLE_MEMORY_NVX, KiB
                glGetIntegerv(0x9049, &available); // CURRENT_AVAILABLE_VIDMEM_NVX, KiB
                snapshot.vramTotalKiB = total;
                snapshot.vramFreeKiB = available;
            }
            return true;
        });
        if (!scene_->rendererReady() || !history_) {
            return;
        }
        const auto& renderer = scene_->renderer();
        constexpr double mib = 1024.0 * 1024.0;
        auto& lines = snapshot.memory;
        lines << QString("Visual poses (last view): %1 updated, %2 reused")
                     .arg(renderer.poseUpdates)
                     .arg(renderer.poseReused);
        lines << QString("Mesh BVH (last view): %1 sphere checks / %2 meshes; %3 groups rejected")
                     .arg(qulonglong(renderer.visibilityStats.leaves))
                     .arg(qulonglong(renderer.visibilityTotal))
                     .arg(qulonglong(renderer.visibilityStats.rejected));
        const auto caches = ResourceBudget::shared().total();
        lines << QString("Shared caches CPU %1 MiB; GPU %2 MiB (uncapped)")
                     .arg(caches.cpu / mib, 0, 'f', 1)
                     .arg(caches.gpu / mib, 0, 'f', 1);
        for (const auto& row : ResourceBudget::shared().breakdown()) {
            lines << QString("   %1: CPU %2 MiB; GPU %3 MiB")
                         .arg(QString::fromStdString(row.name))
                         .arg(row.usage.cpu / mib, 0, 'f', 3)
                         .arg(row.usage.gpu / mib, 0, 'f', 3);
        }
        const auto memory = renderer.memoryUsage();
        lines
            << QString("Level component pools: %1 MiB").arg(world_.storageBytes() / mib, 0, 'f', 2);
        lines << QString("Undo/redo pools + signatures: %1 MiB")
                     .arg(history_->storageBytes() / mib, 0, 'f', 2);
        lines << QString("Audio decoded PCM + voices: %1 MiB (%2 clips)")
                     .arg(play_.audio().memoryBytes() / mib, 0, 'f', 2)
                     .arg(qulonglong(play_.audio().cachedClipCount()));
        lines << QString("Collider visualization vertices (CPU): %1 MiB")
                     .arg(memory.colliderCpu / mib, 0, 'f', 2);
        lines << QString("Mesh vertex buffers (GPU): %1 MiB (%2 meshes)")
                     .arg(memory.meshGpu / mib, 0, 'f', 2)
                     .arg(qulonglong(memory.meshCount));
        lines << QString("Material textures (GPU estimate): %1 MiB")
                     .arg(memory.textureGpu / mib, 0, 'f', 2);
        lines << QString("Shadow atlas (GPU estimate): %1 MiB")
                     .arg(memory.shadowGpu / mib, 0, 'f', 2);
        lines << QString("Model runtime data (CPU estimate): %1 MiB (%2 records)")
                     .arg(memory.modelRuntimeCpu / mib, 0, 'f', 2)
                     .arg(qulonglong(memory.modelRecordCount));
        const auto& budget = LowMemory::coreBudget();
        lines << QString("Low-memory core (adopted allocations only): tracked %1 MiB; peak %2 MiB; "
                         "no engine memory ceiling")
                     .arg(budget.current() / mib, 0, 'f', 2)
                     .arg(budget.peak() / mib, 0, 'f', 2);
        const auto roots = LowMemory::LevelRoot::totals();
        const auto& root = world_.levelMemory();
        lines << QString("World level root: %1 MiB used / %2 MiB reserved; all roots %3, backing "
                         "%4 MiB, lifetime peak %5 MiB")
                     .arg(root.used() / mib, 0, 'f', 2)
                     .arg(root.reserved() / mib, 0, 'f', 2)
                     .arg(qulonglong(roots.roots))
                     .arg(roots.reserved / mib, 0, 'f', 2)
                     .arg(roots.peakReserved / mib, 0, 'f', 2);
        const auto work = Streaming::shared().stats();
        lines << QString("Streaming: %1 ops; %2 MiB; %3 ms; %4 deferred")
                     .arg(work.operations)
                     .arg(work.bytes / mib, 0, 'f', 2)
                     .arg(
                         std::chrono::duration<double, std::milli>(work.elapsed).count(), 0, 'f', 3)
                     .arg(work.deferred);
        const auto& stats = renderer.terrainCounters();
        snapshot.terrain << QString("Nodes tested %1; subtree rejects %2; visible nodes %3")
                                .arg(stats.tested)
                                .arg(stats.culled)
                                .arg(stats.visibleNodes);
        snapshot.terrain
            << QString("Instances %1; draws %2").arg(stats.instances).arg(stats.drawCalls);
        if (stats.gpuTimeAvailable) {
            snapshot.terrain
                << QString("GPU %1 ms (asynchronous last results)").arg(stats.gpuMs, 0, 'f', 3);
        }
    }
    void terrainEdited() {
        dirty_ = documentDirty();
        updateTitle();
        updateViews();
    }
    void updateTitle() {
        const bool prefab = !editingPrefab_.empty();
        setWindowTitle((prefab ? "Prefab: " + QString::fromStdString(editingPrefab_)
                               : QString::fromStdString(
                                     file_.empty() ? "Untitled" : file_.filename().u8string())) +
                       (dirty_ ? " *" : "") +
                       (projectFile_.empty() || prefab
                            ? QString{}
                            : " — " + QString::fromStdString(projectFile_.stem().u8string())) +
                       " — LegacyEngine Qt (experimental)");
        if (undo_) {
            undo_->setEnabled(history_ && history_->canUndo());
        }
        if (redo_) {
            redo_->setEnabled(history_ && history_->canRedo());
        }
        // Level-wide commands wait until the level is back in the Scene.
        for (auto* action : projectActions_) {
            action->setEnabled(!prefab && (action != playAction_ || !play_.active()));
        }
        if (saveAction_) {
            saveAction_->setText(prefab ? "Save prefab" : "Save Level");
        }
        if (exitPrefabAction_) {
            exitPrefabAction_->setVisible(prefab);
        }
        updateEditActionState();
    }
    void updateEditActionState() {
        if (!detachParentAction_) {
            return;
        }
        const auto roots = QtSelection::roots(world_, selection_);
        detachParentAction_->setEnabled(
            !play_.active() && std::any_of(roots.begin(), roots.end(), [&](Entity entity) {
                return getParent(world_, entity) != Entity{};
            }));
    }
    bool confirmDiscard() {
        if (scene_) {
            dirty_ = documentDirty();
        }
        if (components_ && !components_->confirmPending()) {
            return false;
        }
        if (!dirty_) {
            return true;
        }
        const auto choice =
            QMessageBox::question(this,
                                  editingPrefab_.empty() ? "Unsaved level" : "Unsaved prefab",
                                  editingPrefab_.empty() ? "Save level changes before continuing?"
                                                         : "Save prefab changes before continuing?",
                                  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                                  QMessageBox::Save);
        if (choice == QMessageBox::Save) {
            return saveScene(false);
        }
        return choice == QMessageBox::Discard;
    }
    void undoRedo(bool redo) {
        if (components_ && !components_->confirmPending()) {
            return;
        }
        scene_->cancelManipulation();
        try {
            if (history_ &&
                (redo ? history_->redo(world_, selected_) : history_->undo(world_, selected_))) {
                dirty_ = documentDirty();
                updateTitle();
                rebuildHierarchy();
            } else if (history_ && !history_->error.empty()) {
                log(QString::fromStdString(history_->error));
            }
        } catch (const std::exception& e) {
            log(QString::fromUtf8(e.what()));
        }
    }
    void normalizeSelection() {
        selection_ = QtSelection::clean(world_, selection_);
        if (!world_.has<Transform>(selected_)) {
            selected_ = {};
            selection_.clear();
        } else if (std::find(selection_.begin(), selection_.end(), selected_) == selection_.end()) {
            selection_ = {selected_};
        }
        updateEditActionState();
    }
    void rebuildHierarchy() {
        normalizeSelection();
        refreshing_ = true;
        hierarchy_->clear();
        std::map<std::uint32_t, QTreeWidgetItem*> items;
        auto key = [](Entity e) { return std::uint32_t(e.generation) << 16 | e.index; };
        for (auto e : world_.entities()) {
            if (world_.has<TerrainTreeMember>(e)) {
                continue;
            }
            const auto* name = world_.tryGet<ObjectName>(e);
            auto* item = new QTreeWidgetItem(QStringList{name ? QString::fromStdString(name->value)
                                                              : QString("Object %1").arg(e.index)});
            item->setData(0, Qt::UserRole, unsigned(e.index));
            item->setData(0, Qt::UserRole + 1, unsigned(e.generation));
            items[key(e)] = item;
        }
        for (auto e : world_.entities()) {
            const auto found = items.find(key(e));
            if (found == items.end()) {
                continue;
            }
            const auto parent = items.find(key(getParent(world_, e)));
            if (parent != items.end() && parent->second != found->second) {
                parent->second->addChild(found->second);
            } else {
                hierarchy_->addTopLevelItem(found->second);
            }
        }
        const auto current = items.find(key(selected_));
        if (current != items.end()) {
            hierarchy_->setCurrentItem(current->second, 0, QItemSelectionModel::NoUpdate);
        }
        for (auto entity : selection_) {
            const auto item = items.find(key(entity));
            if (item != items.end()) {
                item->second->setSelected(true);
            }
        }
        hierarchy_->expandAll();
        refreshing_ = false;
        refreshInspector();
        updateViews();
    }
    void copySelection() {
        if (!world_.alive(selected_) || !components_->confirmPending()) {
            return;
        }
        scene_->cancelManipulation();
        try {
            normalizeSelection();
            clipboard_.copy(world_, selection_, selected_);
            log("Copied selected object forest (current project).");
        } catch (const std::exception& error) {
            log("Copy failed: " + QString::fromUtf8(error.what()));
        }
    }
    void pasteSelection() {
        if (!clipboard_.available() || !components_->confirmPending()) {
            return;
        }
        scene_->cancelManipulation();
        try {
            const auto pasted = clipboard_.paste(world_);
            if (!world_.alive(pasted.primary)) {
                return;
            }
            selected_ = pasted.primary;
            selection_ = pasted.selection;
            for (auto root : selection_) {
                adoptIntoEditingPrefab(root);
            }
            updateHierarchy(world_);
            edited();
            rebuildHierarchy();
            scene_->focusSelection();
        } catch (const std::exception& error) {
            log("Paste failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void duplicateSelection() {
        if (components_ && !components_->confirmPending()) {
            return;
        }
        scene_->cancelManipulation();
        if (!world_.has<Transform>(selected_)) {
            return;
        }
        normalizeSelection();
        try {
            const auto duplicated =
                ObjectForests::copy(world_, selection_, selected_, world_, true);
            if (!world_.alive(duplicated.primary)) {
                return;
            }
            selected_ = duplicated.primary;
            selection_ = duplicated.selection;
            edited();
            rebuildHierarchy();
        } catch (const std::exception& error) {
            log("Duplicate failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void createHierarchyObject(int type, Entity parent) {
        if (play_.active() || !validEditorObjectType(type) || !world_.has<Transform>(parent) ||
            (components_ && !components_->confirmPending())) {
            return;
        }
        const std::size_t extra = type == 22 ? 10 : 1;
        if (world_.entities().size() + extra > ProjectIO::maxObjects) {
            log("Level object limit reached");
            return;
        }
        scene_->cancelManipulation();
        const auto oldSelected = selected_;
        const auto oldSelection = selection_;
        auto before = world_.snapshot();
        try {
            const auto& parentPose = world_.get<Transform>(parent);
            const Vec3 position =
                parentPose.position + rotateVector(parentPose.rotation, Vec3{0, 1.5f, 0});
            const auto& meshes = scene_->meshes(); // Grid, plane, cube, sphere, capsule, cone.
            const auto child = createEditorObject(
                world_, type, position, meshes[2], meshes[3], meshes[4], meshes[5], meshes[1]);
            if (!world_.alive(child) || !::setParent(world_, child, parent)) {
                throw std::runtime_error("Cannot create child under the selected object");
            }
            selected_ = child;
            selection_ = {child};
            updateHierarchy(world_);
            edited();
            rebuildHierarchy();
            scene_->focusSelection();
        } catch (const std::exception& error) {
            world_.adopt(std::move(*before));
            selected_ = oldSelected;
            selection_ = oldSelection;
            log("Create child failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void renameHierarchyObject(Entity entity) {
        if (play_.active() || !world_.has<Transform>(entity) ||
            (components_ && !components_->confirmPending())) {
            return;
        }
        scene_->cancelManipulation();
        const auto* current = world_.tryGet<ObjectName>(entity);
        const bool hadName = current != nullptr;
        const std::string previousName = current ? current->value : std::string{};
        const QString initial = hadName ? QString::fromStdString(previousName)
                                        : QString("Object %1").arg(entity.index);
        bool accepted = false;
        const QString name = QInputDialog::getText(
            this, "Rename object", "Object name", QLineEdit::Normal, initial, &accepted);
        const std::string replacement = name.toStdString();
        if (!accepted || (hadName && replacement == previousName) ||
            !world_.has<Transform>(entity)) {
            return;
        }
        selected_ = entity;
        if (std::find(selection_.begin(), selection_.end(), entity) == selection_.end()) {
            selection_ = {entity};
        }
        if (auto* objectName = world_.tryGet<ObjectName>(entity)) {
            objectName->value = replacement;
        } else {
            world_.add(entity, ObjectName{replacement});
        }
        edited();
        rebuildHierarchy();
    }
    void unparentHierarchySelection() {
        if (play_.active() || (components_ && !components_->confirmPending())) {
            return;
        }
        scene_->cancelManipulation();
        normalizeSelection();
        const auto roots = QtSelection::roots(world_, selection_);
        if (std::none_of(roots.begin(), roots.end(), [&](Entity entity) {
                return getParent(world_, entity) != Entity{};
            })) {
            return;
        }
        auto before = world_.snapshot();
        try {
            for (auto entity : roots) {
                if (!::setParent(world_, entity, {})) {
                    throw std::runtime_error("Cannot unparent selected object");
                }
            }
            edited();
            rebuildHierarchy();
        } catch (const std::exception& error) {
            world_.adopt(std::move(*before));
            log("Unparent failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void deleteHierarchySelection() {
        if (play_.active()) {
            log("Stop Play before deleting the selection: the Play level is not the edit level.");
            return;
        }
        if (components_ && !components_->confirmPending()) {
            return;
        }
        normalizeSelection();
        if (!world_.alive(selected_)) {
            return;
        }
        scene_->cancelManipulation();
        const auto roots = QtSelection::roots(world_, selection_);
        for (auto entity : roots) {
            destroyHierarchy(world_, entity);
        }
        selected_ = {};
        selection_.clear();
        edited();
        rebuildHierarchy();
    }
    void createVehicleWheelMeshes(Entity vehicle) {
        if (play_.active() || !world_.has<Vehicle>(vehicle) ||
            (components_ && !components_->confirmPending())) {
            return;
        }
        scene_->cancelManipulation();
        const auto beforeCount = world_.entities().size();
        auto before = world_.snapshot();
        try {
            Vehicles::createWheelMeshes(world_, vehicle, scene_->meshes()[3]);
            if (world_.entities().size() != beforeCount) {
                updateHierarchy(world_);
                edited();
                rebuildHierarchy();
            }
        } catch (const std::exception& error) {
            world_.adopt(std::move(*before));
            log("Create wheel meshes failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void showHierarchyContextMenu(const QPoint& position) {
        auto* item = hierarchy_->itemAt(position);
        if (!item) {
            return;
        }
        const Entity context{std::uint16_t(item->data(0, Qt::UserRole).toUInt()),
                             std::uint16_t(item->data(0, Qt::UserRole + 1).toUInt())};
        if (!world_.has<Transform>(context) || world_.has<TerrainTreeMember>(context)) {
            return;
        }
        if (!play_.active() && components_ && !components_->confirmPending()) {
            rebuildHierarchy();
            return;
        }
        const auto previousBatch = hierarchy_->selectedItems();
        const bool clickedSelected =
            std::find(previousBatch.begin(), previousBatch.end(), item) != previousBatch.end();
        refreshing_ = true;
        if (!clickedSelected) {
            hierarchy_->clearSelection();
            hierarchy_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
            item->setSelected(true);
        } else {
            hierarchy_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
        }
        refreshing_ = false;
        scene_->cancelManipulation();
        selection_.clear();
        for (auto* selectedItem : hierarchy_->selectedItems()) {
            selection_.push_back(
                {std::uint16_t(selectedItem->data(0, Qt::UserRole).toUInt()),
                 std::uint16_t(selectedItem->data(0, Qt::UserRole + 1).toUInt())});
        }
        selection_ = QtSelection::clean(world_, selection_);
        selected_ = context;
        if (std::find(selection_.begin(), selection_.end(), context) == selection_.end()) {
            selection_.push_back(context);
        }
        scene_->setSelection(selected_, selection_);
        refreshInspector();

        const bool canEdit = !play_.active();
        QMenu menu(this);
        auto* createChild = menu.addMenu("Create child");
        auto addCreateAction = [](QMenu* target, const char* label, int type) {
            auto* action = target->addAction(QString::fromUtf8(label));
            action->setData(type);
        };
        auto* audio = createChild->addMenu("Audio");
        addCreateAction(audio, "Audio Source", 6);
        auto* cameras = createChild->addMenu("Cameras");
        addCreateAction(cameras, "Camera", 5);
        addCreateAction(cameras, "FPS", 13);
        addCreateAction(cameras, "TPS", 24);
        addCreateAction(createChild, "Character Controller", 12);
        addCreateAction(createChild, "Empty GameObject", 0);
        auto* environment = createChild->addMenu("Environment");
        addCreateAction(environment, "Clouds", 19);
        addCreateAction(environment, "Fog", 20);
        addCreateAction(environment, "River", 21);
        addCreateAction(environment, "Skybox", 11);
        addCreateAction(environment, "Terrain", 18);
        addCreateAction(environment, "Water", 23);
        addCreateAction(createChild, "Laser", 16);
        auto* lights = createChild->addMenu("Lights");
        addCreateAction(lights, "DirectionalLight", 7);
        addCreateAction(lights, "PointLight", 8);
        addCreateAction(lights, "SpotLight", 9);
        addCreateAction(createChild, "LightShafts", 17);
        addCreateAction(createChild, "Particles", 15);
        addCreateAction(createChild, "Raycast", 14);
        auto* shapes = createChild->addMenu("Shape");
        addCreateAction(shapes, "Capsule", 1);
        addCreateAction(shapes, "Cone", 2);
        addCreateAction(shapes, "Cube", 3);
        addCreateAction(shapes, "Plane", 10);
        addCreateAction(shapes, "Sphere", 4);
        addCreateAction(createChild, "Vehicle", 22);
        createChild->setEnabled(canEdit);

        menu.addSeparator();
        auto* rename = menu.addAction("Rename...");
        rename->setShortcut(QKeySequence(Qt::Key_F2));
        auto* duplicate = menu.addAction("Duplicate");
        auto* unparent = menu.addAction("Unparent");
        const auto roots = QtSelection::roots(world_, selection_);
        unparent->setEnabled(canEdit && std::any_of(roots.begin(), roots.end(), [&](Entity entity) {
                               return getParent(world_, entity) != Entity{};
                           }));
        QAction* wheelMeshes = nullptr;
        if (world_.has<Vehicle>(context)) {
            wheelMeshes = menu.addAction("Create wheel meshes");
        }
        auto* remove = menu.addAction("Delete");
        rename->setEnabled(canEdit);
        duplicate->setEnabled(canEdit && !selection_.empty());
        if (wheelMeshes) {
            wheelMeshes->setEnabled(canEdit);
        }
        remove->setEnabled(canEdit && !selection_.empty());
        QAction* chosen = menu.exec(hierarchy_->viewport()->mapToGlobal(position));
        if (!chosen) {
            return;
        }
        if (chosen == rename) {
            renameHierarchyObject(context);
        } else if (chosen == duplicate) {
            duplicateSelection();
        } else if (chosen == unparent) {
            unparentHierarchySelection();
        } else if (chosen == wheelMeshes) {
            createVehicleWheelMeshes(context);
        } else if (chosen == remove) {
            deleteHierarchySelection();
        } else if (chosen->data().isValid()) {
            createHierarchyObject(chosen->data().toInt(), context);
        }
    }
    void chooseParent() {
        if (!components_->confirmPending()) {
            return;
        }
        scene_->cancelManipulation();
        normalizeSelection();
        const auto roots = QtSelection::roots(world_, selection_);
        if (roots.empty()) {
            return;
        }
        auto allowed = [&](Entity parent) {
            return std::all_of(roots.begin(), roots.end(), [&](Entity root) {
                return canParent(world_, root, parent);
            });
        };
        QStringList labels;
        std::vector<Entity> parents;
        for (auto entity : world_.entities()) {
            if (world_.has<TerrainTreeMember>(entity) || !allowed(entity)) {
                continue;
            }
            const auto* name = world_.tryGet<ObjectName>(entity);
            labels.push_back((name ? QString::fromStdString(name->value) : QString("Object")) +
                             QString(" [%1:%2]").arg(entity.index).arg(entity.generation));
            parents.push_back(entity);
        }
        if (parents.empty()) {
            return;
        }
        bool accepted = false;
        const auto chosen =
            QInputDialog::getItem(this,
                                  "Set Parent",
                                  "Parent for selected GameObjects (world poses preserved)",
                                  labels,
                                  0,
                                  false,
                                  &accepted);
        if (!accepted) {
            return;
        }
        const auto index = labels.indexOf(chosen);
        if (index < 0) {
            return;
        }
        try {
            const auto parent = parents.at(std::size_t(index));
            if (!allowed(parent)) {
                throw std::runtime_error("Parent is no longer valid for the whole selection");
            }
            auto before = world_.snapshot();
            try {
                for (auto root : roots) {
                    if (!::setParent(world_, root, parent)) {
                        throw std::runtime_error("Cannot parent selected root");
                    }
                }
                updateHierarchy(world_);
            } catch (...) {
                world_.adopt(std::move(*before));
                throw;
            }
            edited();
            rebuildHierarchy();
        } catch (const std::exception& error) {
            log("Parenting failed: " + QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    bool openScene(QString requested = {}, bool discardConfirmed = false) {
        if (play_.active()) {
            stopPlay();
        }
        if (!exitPrefabMode(true)) {
            return false;
        }
        if (!discardConfirmed && !confirmDiscard()) {
            return false;
        }
        const auto path =
            requested.isEmpty()
                ? QFileDialog::getOpenFileName(
                      this, "Open level", {}, "LegacyEngine levels (*.level)")
                : requested;
        if (path.isEmpty()) {
            return false;
        }
        try {
            World staged;
            OrbitCamera camera;
            std::string source, error, directory;
            if (!ProjectIO::load(path.toStdString(),
                                 staged,
                                 source,
                                 camera,
                                 scene_->meshes(),
                                 error,
                                 &directory)) {
                throw std::runtime_error(error);
            }
            auto file = std::filesystem::absolute(std::filesystem::u8path(path.toStdString()));
            auto root = file.parent_path();
            bool found = false;
            for (auto parent = root; !parent.empty();) {
                if (parent.filename() == "Assets") {
                    root = parent;
                    found = true;
                    break;
                }
                const auto next = parent.parent_path();
                if (next == parent) {
                    break;
                }
                parent = next;
            }
            if (!found) {
                root = file.parent_path() /
                       std::filesystem::u8path(directory.empty() ? "Assets" : directory);
            }
            if (AssetManager::extension(file) == ".legacy") {
                LevelSystem registry(scene_->meshes());
                registry.setRoot(root);
                if (!registry.error.empty()) {
                    throw std::runtime_error(registry.error);
                }
                if (!registry.names().empty()) {
                    const auto start =
                        registry.current().empty() ? registry.names().front() : registry.current();
                    AssetManager assets;
                    assets.root = root;
                    file = assets.resolve(LevelSystem::path(start));
                    if (!ProjectIO::load(
                            file.u8string(), staged, source, camera, scene_->meshes(), error)) {
                        throw std::runtime_error(error);
                    }
                }
            }
            const auto openedProject =
                AssetManager::extension(std::filesystem::u8path(path.toStdString())) == ".legacy";
            if (openedProject) {
                projectFile_ =
                    std::filesystem::absolute(std::filesystem::u8path(path.toStdString()));
            } else if (assetRoot_.lexically_normal() != root.lexically_normal()) {
                projectFile_.clear();
            }
            scene_->cancelManipulation();
            if (assetRoot_.lexically_normal() != root.lexically_normal()) {
                clipboard_.clear();
            }
            world_.adopt(std::move(staged));
            file_ = file;
            assetRoot_ = root.lexically_normal();
            if (levels_) {
                levels_->setRoot(assetRoot_);
            }
            source_ = std::move(source);
            selected_ = {};
            scene_->setAssetRoot(assetRoot_);
            gameView_->setAssetRoot(assetRoot_);
            scene_->setCamera(camera);
            AssetManager projectAssets;
            projectAssets.root = assetRoot_;
            LayerSettings layers;
            layers.load(projectAssets);
            TagSettings tags;
            tags.load(projectAssets);
            if (!layers.error.empty()) {
                log("Layers: " + QString::fromStdString(layers.error));
            }
            if (!tags.error.empty()) {
                log("Tags: " + QString::fromStdString(tags.error));
            }
            rendering_.root.clear();
            rendering_.load(projectAssets, false, false);
            if (!rendering_.error.empty()) {
                log("Rendering settings: " + QString::fromStdString(rendering_.error));
            }
            applyShadowSettings();
            if (openedProject) {
                rememberProject(projectFile_);
            }
            setAssetRoot(QString::fromStdString(assetRoot_.u8string()));
            history_ = std::make_unique<EditorHistory>(world_);
            savedSignature_ = projectContentState(world_, source_, scene_->camera());
            dirty_ = false;
            updateTitle();
            rebuildHierarchy();
            autosaveClock_.restart();
            log("Opened " + path);
            return true;
        } catch (const std::exception& e) {
            QMessageBox::warning(this, "Open level failed", QString::fromUtf8(e.what()));
            return false;
        }
    }
    bool saveScene(bool saveAs, bool automatic = false) {
        if (!editingPrefab_.empty()) {
            return automatic ? false : savePrefab();
        }
        if (automatic &&
            (file_.empty() || components_->hasPendingDraft() || scene_->manipulating())) {
            return false;
        }
        if (play_.active()) {
            // Autosave skips silently; a manual save explains why nothing was written.
            if (!automatic) {
                requireEditScene("saving");
            }
            return false;
        }
        if (!automatic && components_ && !components_->confirmPending()) {
            return false;
        }
        auto path = file_;
        if (saveAs || path.empty()) {
            const auto chosen = QFileDialog::getSaveFileName(
                this,
                "Save level",
                QString::fromStdString(file_.u8string()),
                "LegacyEngine level (*.level)");
            if (chosen.isEmpty()) {
                return false;
            }
            path = std::filesystem::absolute(std::filesystem::u8path(chosen.toStdString()));
            if (path.extension().empty()) {
                path += ".level";
            }
        }
        try {
            if (path.extension() != ".level" && path.extension() != ".legacy") {
                throw std::runtime_error("Use a .level or .legacy filename");
            }
            auto directory = assetRoot_.empty() ? std::string("Assets")
                                                : std::filesystem::absolute(assetRoot_)
                                                      .lexically_relative(path.parent_path())
                                                      .generic_string();
            const auto encoded =
                ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes(), directory);
            ProjectIO::Loaded checked;
            ProjectIO::decode(encoded, checked, scene_->meshes());
            if (path.extension() == ".level" && !assetRoot_.empty() &&
                std::filesystem::weakly_canonical(path.parent_path()) ==
                    std::filesystem::weakly_canonical(assetRoot_ / "Levels")) {
                LevelSystem registry(scene_->meshes());
                registry.setRoot(assetRoot_);
                if (!registry.error.empty()) {
                    throw std::runtime_error(registry.error);
                }
                registry.save(path.stem().u8string(), world_, source_, scene_->camera());
            } else {
                writeJsonFile(path, parseJson(encoded));
            }
            file_ = path;
            if (levels_ && !assetRoot_.empty()) {
                levels_->refreshLevels();
            }
            savedSignature_ = projectContentState(world_, source_, scene_->camera());
            dirty_ = false;
            updateTitle();
            autosaveClock_.restart();
            log((automatic ? "Autosaved " : "Saved ") + QString::fromStdString(path.u8string()));
            return true;
        } catch (const std::exception& e) {
            if (automatic) {
                log("Autosave failed: " + QString::fromUtf8(e.what()));
            } else {
                QMessageBox::warning(this, "Save level failed", QString::fromUtf8(e.what()));
            }
            return false;
        }
    }
    // The panel sits in the viewport's bottom-right corner, above the frame.
    void placeParticlePanel() {
        if (!particlePanel_ || !scene_) {
            return;
        }
        particlePanel_->adjustSize();
        particlePanel_->move(std::max(0, scene_->width() - particlePanel_->width() - 6),
                             std::max(0, scene_->height() - particlePanel_->height() - 6));
        particlePanel_->raise();
    }
    // Shown (and stepped) only while the selection is an emitter outside Play.
    void updateParticlePreview() {
        if (!particlePanel_ || !scene_) {
            return;
        }
        const bool emitter =
            !play_.active() && world_.alive(selected_) && world_.has<ParticleSystem>(selected_);
        particlePanel_->setVisible(emitter);
        if (!emitter) {
            previewTimer_->stop();
            return;
        }
        placeParticlePanel();
        particlePanel_->refresh();
        previewClock_.start();
        previewTimer_->start();
    }
    void previewParticles() {
        if (play_.active() || !scene_ || !world_.alive(selected_)) {
            return;
        }
        auto* particles = world_.tryGet<ParticleSystem>(selected_);
        if (!particles) {
            updateParticlePreview();
            return;
        }
        const float seconds =
            previewClock_.isValid() ? float(previewClock_.nsecsElapsed()) / 1e9f : 0.f;
        previewClock_.start();
        // Only the selected emitter simulates; other systems are cleared, as in
        // the legacy editor. The preview has no physics scene, so particles do
        // not collide here (Play does).
        Particles::update(world_, seconds, false, false, selected_, particlePanel_->speed());
        particlePanel_->refresh();
        if (particles->playing || particles->paused || !particles->particles.empty()) {
            updateViews();
        }
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == scene_ && event->type() == QEvent::Resize) {
            placeParticlePanel();
        } else if (watched == gameView_ && !gameOwnsPlay_) {
            // While the Game tab only previews the scene it is not an editing
            // view: clicks, wheel and keys must not reach the viewport. Focus
            // events pass, so the window keeps its focus state consistent.
            switch (event->type()) {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick:
            case QEvent::MouseMove:
            case QEvent::Wheel:
            case QEvent::ContextMenu:
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
                return true;
            default:
                break;
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }
    void refreshInspector(bool reloadComponentDraft = true) {
        updateParticlePreview();
        if (components_ && reloadComponentDraft) {
            components_->setAssetRoot(assetRoot_);
            if (!components_->select(selected_)) {
                selected_ = components_->selection();
                rebuildHierarchy();
                return;
            }
        }
        normalizeSelection();
        scene_->setSelection(selected_, selection_);
        refreshing_ = true;
        const auto* transform = world_.tryGet<Transform>(selected_);
        objectInspector_->setEnabled(transform != nullptr);
        if (terrainPanel_) {
            terrainPanel_->setAssetRoot(assetRoot_);
            play_.setAssetRoot(assetRoot_);
            terrainPanel_->refresh();
        }
        if (transform) {
            const auto* name = world_.tryGet<ObjectName>(selected_);
            name_->setText(name ? QString::fromStdString(name->value) : QString{});
            const auto& q = transform->rotation;
            const auto angles = QQuaternion(q.w, q.x, q.y, q.z).toEulerAngles();
            const float values[]{transform->position.x,
                                 transform->position.y,
                                 transform->position.z,
                                 angles.x(),
                                 angles.y(),
                                 angles.z(),
                                 transform->scale.x,
                                 transform->scale.y,
                                 transform->scale.z};
            for (int i = 0; i < 9; ++i) {
                transform_[i]->setValue(values[i]);
            }
        } else {
            name_->clear();
            for (auto* spin : transform_) {
                spin->setValue(0);
            }
        }
        refreshing_ = false;
    }
    void applyTransform() {
        if (refreshing_) {
            return;
        }
        auto* transform = world_.tryGet<Transform>(selected_);
        if (!transform) {
            return;
        }
        auto v = [&](int i) { return float(transform_[i]->value()); };
        transform->position = {v(0), v(1), v(2)};
        const auto q = QQuaternion::fromEulerAngles(v(3), v(4), v(5));
        transform->rotation = {q.x(), q.y(), q.z(), q.scalar()};
        auto scale = [&](int i) {
            const float value = v(i);
            return std::abs(value) < .001f ? (value < 0 ? -.001f : .001f) : value;
        };
        transform->scale = {scale(6), scale(7), scale(8)};
        edited();
        refreshInspector();
    }
    void createPrimitive(int mesh, const QString& name) {
        if (components_ && !components_->confirmPending()) {
            return;
        }
        if (world_.entities().size() >= ProjectIO::maxObjects) {
            log("Level object limit reached");
            return;
        }
        auto entity = world_.create();
        world_.add(entity, ObjectName{name.toStdString()});
        world_.add(entity, Transform{{0, .5f, 0}});
        world_.add(entity, MeshRenderer{scene_->meshes().at(std::size_t(mesh))});
        selected_ = entity;
        adoptIntoEditingPrefab(entity);
        edited();
        rebuildHierarchy();
    }
    enum class MoveChoice { Cancelled, Rewrite, Keep };
    MoveChoice confirmAssetMove(const std::string& relative,
                                const std::string& destination,
                                const QtAssetDependencies::Report& report) {
        const bool references = report.scene || !report.pathMatches.empty();
        QMessageBox confirmation(this);
        confirmation.setIcon(QMessageBox::Warning);
        confirmation.setWindowTitle("Rename/move asset");
        QString detail = QString::fromStdString(relative + " → " + destination) + "\n\n";
        detail += references
                      ? "Literal reference candidates were found. Level changes are recorded in "
                        "level Undo; asset files are edited directly and cannot be undone with "
                        "level Undo."
                      : "No literal reference candidates were found in the scanned files.";
        if (!report.nameMatches.empty()) {
            detail += "\nBasename-only candidates are ambiguous and are not rewritten: " +
                      QString::number(qulonglong(report.nameMatches.size()));
        }
        if (!report.warnings.empty()) {
            detail += "\nUnreadable or skipped paths remain unrewritten: " +
                      QString::number(qulonglong(report.warnings.size()));
        }
        detail +=
            "\n\nMove and rewrite updates the open level in memory (save the level to write it "
            "to disk) and compatible asset documents. Move without rewriting leaves every "
            "reference unchanged.";
        confirmation.setText(detail);
        auto* rewriteButton =
            confirmation.addButton("Move and rewrite references", QMessageBox::AcceptRole);
        auto* keepButton =
            confirmation.addButton("Move without rewriting", QMessageBox::DestructiveRole);
        confirmation.addButton(QMessageBox::Cancel);
        confirmation.setDefaultButton(references ? rewriteButton : keepButton);
        confirmation.exec();
        if (confirmation.clickedButton() == rewriteButton) {
            return MoveChoice::Rewrite;
        }
        if (confirmation.clickedButton() == keepButton) {
            return MoveChoice::Keep;
        }
        return MoveChoice::Cancelled;
    }
    QString rewriteMovedAsset(const std::string& relative,
                              const std::string& destination,
                              bool rewrite,
                              bool directory) {
        QString message = "Moved/renamed asset: " + QString::fromStdString(destination);
        if (!rewrite) {
            return message + " without reference rewriting";
        }
        AssetManager assets;
        assets.root = assetRoot_;
        QtAssetRemap::Result remapped;
        if (QtAssetRemap::remapWorld(world_, assets, relative, destination, directory)) {
            remapped.sceneChanged = true;
        }
        auto documents =
            QtAssetRemap::remapProjectAssets(assets, relative, destination, directory, source_);
        remapped.rewritten = std::move(documents.rewritten);
        remapped.warnings = std::move(documents.warnings);
        if (remapped.sceneChanged) {
            edited();
            message += "; open level references rewritten (level Undo)";
        }
        if (!remapped.rewritten.empty()) {
            message += "; rewrote " + QString::number(qulonglong(remapped.rewritten.size())) +
                       " asset document(s)";
        }
        for (const auto& warning : remapped.warnings) {
            log("Reference rewrite incomplete: " + QString::fromStdString(warning));
        }
        if (!remapped.warnings.empty()) {
            message += "; some documents could not be rewritten";
        }
        return message;
    }
    void moveAssetFile(const QModelIndex& index, bool rename) {
        try {
            if (assetRoot_.empty() || !index.isValid() || files_->isDir(index)) {
                throw std::runtime_error("Choose an asset file");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            const auto source = assets.resolve(relative);
            const auto stamp = std::filesystem::last_write_time(source);
            const auto size = std::filesystem::file_size(source);
            std::string destination;
            if (rename) {
                bool accepted = false;
                const auto name =
                    QInputDialog::getText(this,
                                          "Rename asset file",
                                          "New filename (same extension)",
                                          QLineEdit::Normal,
                                          QString::fromStdString(path.filename().u8string()),
                                          &accepted);
                if (!accepted) {
                    return;
                }
                const auto leaf = std::filesystem::u8path(name.toStdString());
                QtAssetCreation::validateLeaf(leaf);
                destination =
                    (std::filesystem::path(relative).parent_path() / leaf).generic_string();
            } else {
                const auto chosen = QFileDialog::getExistingDirectory(
                    this,
                    "Move asset to existing project folder",
                    QString::fromStdString(assetRoot_.u8string()));
                if (chosen.isEmpty()) {
                    return;
                }
                const auto folder = std::filesystem::weakly_canonical(
                    std::filesystem::u8path(chosen.toStdString()));
                const auto root = std::filesystem::weakly_canonical(assetRoot_);
                destination = (folder / path.filename()).lexically_relative(root).generic_string();
            }
            if (relative == destination) {
                return;
            }
            (void)assets.resolve(destination);
            const auto scene =
                ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes());
            QtAssetDependencyDialog scan(this, assets, relative, scene);
            if (!scan.result) {
                throw std::runtime_error("Reference scan did not finish successfully");
            }
            const auto choice = confirmAssetMove(relative, destination, *scan.result);
            if (choice == MoveChoice::Cancelled) {
                return;
            }
            if (std::filesystem::last_write_time(source) != stamp ||
                std::filesystem::file_size(source) != size) {
                throw std::runtime_error(
                    "Source changed during inspection; retry from the current file");
            }
            if (ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes()) != scene) {
                throw std::runtime_error(
                    "Open level changed during inspection; retry the reference scan");
            }
            QtAssetFileMove::move(assets, relative, destination);
            auto message =
                rewriteMovedAsset(relative, destination, choice == MoveChoice::Rewrite, false);
            updateViews();
            revealAsset(
                files_->index(QString::fromStdString(assets.resolve(destination).u8string())));
            log(message);
        } catch (const std::exception& error) {
            log("Cannot rename/move asset: " + QString::fromUtf8(error.what()));
        }
    }
    void moveAssetFolder(const QModelIndex& index, bool rename) {
        try {
            if (assetRoot_.empty() || !index.isValid() || !files_->isDir(index)) {
                throw std::runtime_error("Choose an asset folder");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            if (relative.empty() || relative == ".") {
                throw std::runtime_error("The Assets root cannot be renamed or moved");
            }
            const auto source = assets.resolve(relative);
            if (!source_.empty() &&
                (source_ == relative ||
                 source_.compare(0, relative.size() + 1, relative + "/") == 0)) {
                throw std::runtime_error("The open level is inside this folder; close it first");
            }
            const auto stamp = std::filesystem::last_write_time(source);
            std::size_t entries = 0;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(source)) {
                (void)entry;
                ++entries;
            }
            std::string destination;
            if (rename) {
                bool accepted = false;
                const auto name =
                    QInputDialog::getText(this,
                                          "Rename asset folder",
                                          "New folder name",
                                          QLineEdit::Normal,
                                          QString::fromStdString(path.filename().u8string()),
                                          &accepted);
                if (!accepted) {
                    return;
                }
                const auto leaf = std::filesystem::u8path(name.toStdString());
                QtAssetCreation::validateLeaf(leaf);
                destination =
                    (std::filesystem::path(relative).parent_path() / leaf).generic_string();
            } else {
                const auto chosen = QFileDialog::getExistingDirectory(
                    this,
                    "Move folder to existing project folder",
                    QString::fromStdString(assetRoot_.u8string()));
                if (chosen.isEmpty()) {
                    return;
                }
                const auto folder = std::filesystem::weakly_canonical(
                    std::filesystem::u8path(chosen.toStdString()));
                const auto root = std::filesystem::weakly_canonical(assetRoot_);
                destination = (folder / path.filename()).lexically_relative(root).generic_string();
            }
            if (relative == destination) {
                return;
            }
            (void)assets.resolve(destination);
            const auto scene =
                ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes());
            QtAssetDependencyDialog scan(this, assets, relative, scene);
            if (!scan.result) {
                throw std::runtime_error("Reference scan did not finish successfully");
            }
            const auto choice = confirmAssetMove(relative, destination, *scan.result);
            if (choice == MoveChoice::Cancelled) {
                return;
            }
            std::size_t current = 0;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(source)) {
                (void)entry;
                ++current;
            }
            if (std::filesystem::last_write_time(source) != stamp || current != entries) {
                throw std::runtime_error(
                    "Folder changed during inspection; retry the reference scan");
            }
            if (ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes()) != scene) {
                throw std::runtime_error(
                    "Open level changed during inspection; retry the reference scan");
            }
            QtAssetFileMove::moveDirectory(assets, relative, destination);
            auto message =
                rewriteMovedAsset(relative, destination, choice == MoveChoice::Rewrite, true);
            updateViews();
            revealAsset(
                files_->index(QString::fromStdString(assets.resolve(destination).u8string())));
            log(message);
        } catch (const std::exception& error) {
            log("Cannot rename/move folder: " + QString::fromUtf8(error.what()));
        }
    }
    void showAssetReferences(const QModelIndex& index) {
        try {
            if (assetRoot_.empty() || !index.isValid()) {
                throw std::runtime_error("Choose a project asset file or folder first");
            }
            AssetManager assets;
            assets.root = assetRoot_;
            const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            (void)assets.resolve(relative);
            const auto scene =
                ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes());
            QtAssetDependencyDialog dialog(this, assets, relative, scene);
        } catch (const std::exception& error) {
            log("Cannot inspect references: " + QString::fromUtf8(error.what()));
        }
    }
    void createAsset(int kind, QModelIndex destination = {}) {
        try {
            if (assetRoot_.empty()) {
                throw std::runtime_error("Open a project before creating assets");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            if (!destination.isValid()) {
                destination = assets_->currentIndex();
            }
            auto directory = std::filesystem::absolute(assetRoot_);
            if (destination.isValid()) {
                directory = std::filesystem::u8path(files_->filePath(destination).toStdString());
                if (!files_->isDir(destination)) {
                    directory = directory.parent_path();
                }
            }
            AssetManager assets;
            assets.root = assetRoot_;
            auto folder = directory.lexically_relative(std::filesystem::absolute(assetRoot_))
                              .generic_string();
            if (folder == ".") {
                folder.clear();
            }
            directory = assets.resolve(folder);
            if (!std::filesystem::is_directory(directory)) {
                throw std::runtime_error("Choose an existing asset folder");
            }
            const char* defaults[]{"New Folder",
                                   "NewScript.luau",
                                   "NewText.txt",
                                   "NewMaterial.mat",
                                   "NewPrefab.prefab"};
            const char* extensions[]{"", ".luau", ".txt", ".mat", ".prefab"};
            if (kind < 0 || kind > 4) {
                return;
            }
            bool accepted = false;
            const auto chosen = QInputDialog::getText(this,
                                                      "Create asset — new name only",
                                                      "Filename in selected asset folder",
                                                      QLineEdit::Normal,
                                                      QString::fromLatin1(defaults[kind]),
                                                      &accepted);
            if (!accepted) {
                return;
            }
            const auto leaf = std::filesystem::u8path(chosen.toStdString());
            QtAssetCreation::validateLeaf(leaf);
            if (kind && AssetManager::extension(leaf) != extensions[kind]) {
                throw std::runtime_error("Keep the requested asset extension");
            }
            const auto relative = (std::filesystem::path(folder) / leaf).generic_string();
            const auto path = assets.resolve(relative);
            if (std::filesystem::exists(path) || std::filesystem::is_symlink(directory / leaf)) {
                throw std::runtime_error("An asset already exists at this name");
            }
            if (kind == 0) {
                if (!std::filesystem::create_directory(path)) {
                    throw std::runtime_error("Cannot create folder");
                }
            } else if (kind == 3) {
                QtMaterialDialog dialog(this, assetRoot_, relative, true);
                if (dialog.exec() != QDialog::Accepted) {
                    return;
                }
            } else {
                std::string contents;
                if (kind == 1) {
                    contents =
                        "-- Attach this script explicitly to an object.\n\nfunction onStart()\nend\n\nfunction onUpdate(dt)\nend\n";
                } else if (kind == 4) {
                    contents = QtAssetCreation::prefabDocument(world_, selected_, scene_->meshes());
                }
                QtAssetCreation::writeNew(path, contents);
            }
            ++modelAssetRevision;
            revealAsset(files_->index(QString::fromStdString(path.u8string())));
            log("Created " + QString::fromStdString(relative) +
                ". Level attachment/link unchanged.");
        } catch (const std::exception& error) {
            log("Cannot create asset: " + QString::fromUtf8(error.what()));
        }
    }
    void trashAsset(const QModelIndex& index) {
        try {
            if (assetRoot_.empty() || !index.isValid() || files_->isDir(index)) {
                throw std::runtime_error("Choose a regular project asset file");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            if (QMessageBox::warning(
                    this,
                    "Move asset to Trash",
                    QString::fromStdString(relative) +
                        "\nThe import sidecar, if present, follows its owner. Level and asset references are NOT rewritten; users of this file may become missing. This is separate from level undo. Restore is available for this session; the desktop can empty Trash. Continue?",
                    QMessageBox::Yes | QMessageBox::Cancel,
                    QMessageBox::Cancel) != QMessageBox::Yes) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            assetTrash_.remove(assets, relative);
            updateViews();
            log("Moved asset to Trash. Use Assets > Restore last trashed asset; level references were left unchanged.");
        } catch (const std::exception& error) {
            log("Cannot trash asset: " + QString::fromUtf8(error.what()));
        }
    }
    void trashAssetFolder(const QModelIndex& index) {
        try {
            if (assetRoot_.empty() || !index.isValid() || !files_->isDir(index)) {
                throw std::runtime_error("Choose an asset folder");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            if (relative.empty() || relative == ".") {
                throw std::runtime_error("The Assets root cannot be trashed");
            }
            if (!source_.empty() &&
                (source_ == relative ||
                 source_.compare(0, relative.size() + 1, relative + "/") == 0)) {
                throw std::runtime_error("The open level is inside this folder; close it first");
            }
            if (QMessageBox::warning(
                    this,
                    "Move folder to Trash",
                    QString::fromStdString(relative) +
                        "\nFolder contents move to the system Trash together. Level and asset "
                        "references are NOT rewritten. This is separate from level undo. Restore "
                        "is available for this session; the desktop can empty Trash. Continue?",
                    QMessageBox::Yes | QMessageBox::Cancel,
                    QMessageBox::Cancel) != QMessageBox::Yes) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            assetTrash_.removeDirectory(assets, relative);
            updateViews();
            log("Moved folder to Trash. Use Assets > Restore last trashed asset; level references "
                "were left unchanged.");
        } catch (const std::exception& error) {
            log("Cannot trash folder: " + QString::fromUtf8(error.what()));
        }
    }
    void restoreTrashedAsset() {
        try {
            if (assetRoot_.empty()) {
                throw std::runtime_error("Open the original asset root first");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            assetTrash_.restoreLast(assets);
            updateViews();
            log("Restored session Trash batch; level references were not rewritten.");
        } catch (const std::exception& error) {
            log("Cannot restore asset: " + QString::fromUtf8(error.what()));
        }
    }
    void editModelImportSettings(const QModelIndex& index) {
        try {
            if (assetRoot_.empty() || !index.isValid() || files_->isDir(index)) {
                throw std::runtime_error("Choose a project model first");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            const auto file = std::filesystem::u8path(files_->filePath(index).toStdString());
            const auto relative =
                file.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            (void)assets.resolve(relative);
            QtModelImportSettingsDialog dialog(this, assets, relative);
            if (dialog.exec() == QDialog::Accepted) {
                updateViews();
                log("Saved shared model import settings. Authored collider sizes were not changed.");
            }
        } catch (const std::exception& error) {
            log("Cannot edit import settings: " + QString::fromUtf8(error.what()));
        }
    }
    void convertAsset(const QModelIndex& index) {
        try {
            if (assetRoot_.empty() || !index.isValid() || files_->isDir(index)) {
                throw std::runtime_error("Choose a project source model first");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            const auto root = std::filesystem::weakly_canonical(assetRoot_);
            const auto source = std::filesystem::weakly_canonical(
                std::filesystem::u8path(files_->filePath(index).toStdString()));
            auto suggested = source;
            suggested.replace_extension(".lemesh");
            const auto chosen =
                QFileDialog::getSaveFileName(this,
                                             "Convert model — new file only",
                                             QString::fromStdString(suggested.u8string()),
                                             "Cooked model (*.lemesh)",
                                             nullptr,
                                             QFileDialog::DontConfirmOverwrite);
            if (chosen.isEmpty()) {
                return;
            }
            const auto output =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()));
            const auto relative = output.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                throw std::runtime_error("Choose an output inside this project's asset root");
            }
            AssetManager assets;
            assets.root = root;
            QtModelConversionDialog dialog(this,
                                           assets,
                                           source.lexically_relative(root).generic_string(),
                                           relative.generic_string());
            updateViews();
        } catch (const std::exception& error) {
            log("Cannot convert model: " + QString::fromUtf8(error.what()));
        }
    }
    void importAssets(bool directory, QModelIndex destination = {}) {
        try {
            if (assetRoot_.empty()) {
                throw std::runtime_error("Open a project before importing assets");
            }
            if (components_ && !components_->confirmPending()) {
                return;
            }
            std::string folder;
            if (!destination.isValid()) {
                destination = assets_->currentIndex();
            }
            if (destination.isValid()) {
                auto path = std::filesystem::u8path(files_->filePath(destination).toStdString());
                if (!files_->isDir(destination)) {
                    path = path.parent_path();
                }
                folder =
                    path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
                if (folder == ".") {
                    folder.clear();
                }
            }
            AssetManager assets;
            assets.root = assetRoot_;
            (void)assets.resolve(folder);
            std::vector<std::filesystem::path> sources;
            if (directory) {
                const auto chosen = QFileDialog::getExistingDirectory(
                    this, "Import folder (preserve dependency layout)");
                if (chosen.isEmpty()) {
                    return;
                }
                sources.push_back(std::filesystem::u8path(chosen.toStdString()));
            } else {
                const auto chosen = QFileDialog::getOpenFileNames(
                    this, "Import assets — model sources remain unconverted", {}, "All files (*)");
                if (chosen.isEmpty()) {
                    return;
                }
                for (const auto& file : chosen) {
                    sources.push_back(std::filesystem::u8path(file.toStdString()));
                }
            }
            QtAssetImportDialog dialog(this, assets, folder, std::move(sources));
            updateViews();
            log("Asset import batch finished; see its per-item results. Source files remain unchanged.");
        } catch (const std::exception& error) {
            log("Cannot import: " + QString::fromUtf8(error.what()));
        }
    }
    void openAsset(const QModelIndex& index, bool sceneAction = false) {
        const auto filename = files_->filePath(index);
        if (files_->isDir(index)) {
            return;
        }
        const auto file = std::filesystem::u8path(filename.toStdString());
        const auto extension = AssetManager::extension(file);
        if (extension == ".level" || extension == ".legacy") {
            openScene(filename);
            return;
        }
        if (assetRoot_.empty()) {
            log("Open a level first to establish its asset root.");
            return;
        }
        if (components_ && !components_->confirmPending()) {
            return;
        }
        try {
            AssetManager assets;
            assets.root = assetRoot_;
            const auto path =
                file.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            const auto resolved = assets.resolve(path);
            (void)resolved;
            if (!sceneAction) {
                if (Prefabs::asset(path) || modelAsset(path)) {
                    viewQtSceneAsset(this, assets, path);
                } else if (materialAsset(path)) {
                    QtMaterialDialog dialog(this, assetRoot_, path, false);
                    dialog.exec();
                } else if (animationAsset(path)) {
                    auto assignClip = [this](Entity target, const std::string& clip, bool loop) {
                        if (play_.active() || !history_ || !world_.alive(target)) {
                            log("Stop Play and select a live level object before assigning an animation.");
                            return false;
                        }
                        try {
                            history_->commit(world_, target);
                            if (!world_.has<Animation>(target)) {
                                world_.add(target, Animation{});
                            }
                            auto& animation = world_.get<Animation>(target);
                            animation.clip = clip;
                            animation.loop = loop;
                            edited(); // Commits the post-assignment state as one Undo step.
                            refreshInspector();
                            return true;
                        } catch (const std::exception& error) {
                            log("Animation assignment failed: " + QString::fromUtf8(error.what()));
                            return false;
                        }
                    };
                    QtAnimationEditorDialog editor(this,
                                                   assets,
                                                   path,
                                                   &world_,
                                                   selected_,
                                                   [this] { return !play_.active(); },
                                                   std::move(assignClip));
                    editor.exec();
                    refreshInspector();
                    updateViews();
                } else if (cubemapAsset(path)) {
                    QtCubemapDialog dialog(this, assets, path);
                    if (dialog.exec() == QDialog::Accepted) {
                        updateViews();
                    }
                } else if (audioAsset(path)) {
                    auditionQtClip(this, assetRoot_, path);
                } else if (textureAsset(path) || extension == ".gif" || extension == ".webp") {
                    viewQtImage(this, resolved);
                } else if (Terrains::asset(path)) {
                    QtDocumentViewers::viewTerrainAsset(this, assets, path);
                } else if (Animators::controllerAsset(path)) {
                    QtAnimatorDialog editor(this, assets, path, &world_, selected_);
                    editor.exec();
                } else if (extension == ".luau" || extension == ".lua" || extension == ".ls") {
                    QtScriptEditor editor(this, assetRoot_, file);
                    editor.exec();
                } else if (extension == ".txt" || extension == ".json" || extension == ".md" ||
                           extension == ".xml" || extension == ".csv" || extension == ".glsl" ||
                           extension == ".hlsl" || extension == ".cg" || extension == ".ini" ||
                           extension == ".yaml" || extension == ".yml" || extension == ".toml") {
                    QtDocumentViewers::viewTextAsset(this, assets, path);
                } else {
                    log("No explicit viewer available for this asset type yet.");
                }
                return;
            }
            if (materialAsset(path)) {
                auto* renderer = world_.tryGet<MeshRenderer>(selected_);
                if (!renderer) {
                    throw std::runtime_error("Select a mesh before assigning a material");
                }
                (void)loadMaterial(assets, path);
                renderer->material = path;
                renderer->materialLease.reset();
                edited();
                log("Assigned material " + filename);
                return;
            }
            std::vector<Entity> created;
            try {
                if (Prefabs::asset(path)) {
                    selected_ = Prefabs::spawn(assets, path, world_, scene_->meshes(), {}, Quat{});
                } else if (modelAsset(path)) {
                    const auto document = modelMetadata(assets, path);
                    if (document->at("version") == 2) {
                        const auto& parts = document->at("parts");
                        if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
                            throw std::runtime_error("Invalid model parts");
                        }
                        if (world_.entities().size() + parts.size() + 1 > ProjectIO::maxObjects) {
                            throw std::runtime_error("Level object limit exceeded");
                        }
                        const auto root = world_.create();
                        created.push_back(root);
                        world_.add(root, ObjectName{file.stem().u8string()});
                        world_.add(root, Transform{});
                        for (const auto& part : parts) {
                            const auto mesh = part.at("mesh").get<std::string>();
                            const auto material = part.value("material", std::string{});
                            if (!modelAsset(mesh) ||
                                (!material.empty() && !materialAsset(material))) {
                                throw std::runtime_error("Invalid model part paths");
                            }
                            (void)assets.resolve(assetContainerPath(mesh).generic_string());
                            const auto child = world_.create();
                            created.push_back(child);
                            world_.add(child, ObjectName{part.value("name", std::string("Mesh"))});
                            world_.add(child, Transform{});
                            MeshRenderer renderer;
                            renderer.model = mesh;
                            renderer.material = material;
                            world_.add(child, std::move(renderer));
                            ::setParent(world_, child, root);
                        }
                        selected_ = root;
                    } else {
                        const auto e = world_.create();
                        created.push_back(e);
                        world_.add(e, ObjectName{file.stem().u8string()});
                        world_.add(e, Transform{});
                        MeshRenderer renderer;
                        renderer.model = path;
                        world_.add(e, std::move(renderer));
                        selected_ = e;
                    }
                } else {
                    log("No Qt editor migrated for this asset type yet.");
                    return;
                }
                for (auto createdEntity : created) {
                    adoptIntoEditingPrefab(createdEntity);
                }
            } catch (...) {
                for (auto it = created.rbegin(); it != created.rend(); ++it) {
                    world_.destroy(*it);
                }
                throw;
            }
            edited();
            rebuildHierarchy();
            log("Placed " + filename);
        } catch (const std::exception& error) {
            log(QString::fromUtf8(error.what()));
        }
    }
    void rememberProject(const std::filesystem::path& path) {
        QSettings settings;
        auto recent = settings.value("projects/recent").toStringList();
        const auto normalized =
            QString::fromStdString(std::filesystem::weakly_canonical(path).u8string());
        recent.removeAll(normalized);
        recent.prepend(normalized);
        while (recent.size() > 12) {
            recent.removeLast();
        }
        settings.setValue("projects/recent", recent);
    }
    bool newProject() {
        if (!exitPrefabMode(true)) {
            return false;
        }
        if (!confirmDiscard()) {
            return false;
        }
        const auto selected = QFileDialog::getSaveFileName(
            this, "Create project in a new folder", {}, "LegacyEngine project (*.legacy)");
        if (selected.isEmpty()) {
            return false;
        }
        try {
            const auto project = ProjectCreation::create(
                std::filesystem::u8path(selected.toStdString()), [this](const auto& file) {
                    World empty;
                    std::string error;
                    if (!ProjectIO::save(
                            file.u8string(), empty, "", OrbitCamera{}, scene_->meshes(), error)) {
                        throw std::runtime_error(error);
                    }
                    LevelSystem levels(scene_->meshes());
                    levels.setRoot(file.parent_path() / "Assets");
                    if (!levels.error.empty()) {
                        throw std::runtime_error(levels.error);
                    }
                    levels.create("Main");
                    levels.commit("Main", true);
                });
            return openScene(QString::fromStdString(project.u8string()), true);
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Create project failed", QString::fromUtf8(error.what()));
            return false;
        }
    }
    void openProject() {
        showProjectLauncher();
    }
    bool openProjectFile() {
        const auto path = QFileDialog::getOpenFileName(
            this, "Open project", {}, "LegacyEngine project (*.legacy)");
        return !path.isEmpty() && openScene(path);
    }
    void projectSettings() {
        if (assetRoot_.empty()) {
            QMessageBox::information(this,
                                     "Project settings",
                                     "Open a project or level to establish its asset root first.");
            return;
        }
        if (!rendering_.error.empty()) {
            QMessageBox::warning(
                this,
                "Project settings",
                "Rendering settings could not be loaded. Fix the file before editing: " +
                    QString::fromStdString(rendering_.error));
            return;
        }
        AssetManager assets;
        assets.root = assetRoot_;
        if (editQtRenderSettings(this, assets, rendering_)) {
            applyShadowSettings();
            log("Saved rendering settings (separate from level undo history).");
        }
    }
    void applyShadowSettings() {
        scene_->setShadowSettings(rendering_.shadows);
        if (gameView_) {
            gameView_->setShadowSettings(rendering_.shadows);
        }
    }
    void applyPreferences() {
        scene_->setPreferences(preferences_);
        if (gameView_) {
            gameView_->setPreferences(gamePreferences());
        }
        // Custom .toml themes (legacy format) from the engine and working
        // directories, then the built-in palettes.
        std::string themeErrors;
        const auto custom = QtThemes::discover(
            {engineDataRoot / "Themes", std::filesystem::current_path() / "Themes"}, themeErrors);
        if (!themeErrors.empty() && themeErrors != themeErrors_) {
            themeErrors_ = themeErrors;
            log(QString::fromStdString(themeErrors));
        }
        const auto found =
            std::find_if(custom.begin(), custom.end(), [this](const QtThemes::Custom& entry) {
                return entry.path.string() == preferences_.customTheme;
            });
        const auto& builtin = QtThemes::builtin();
        QColor iconColor = qApp->palette().color(QPalette::ButtonText);
        if (found != custom.end()) {
            qApp->setStyleSheet(QtThemes::styleSheet(found->colors));
            iconColor = QColor(QtThemes::hex(found->colors.text, found->colors.window));
        } else if (preferences_.theme >= 3 && preferences_.theme < 3 + int(builtin.size())) {
            const auto& colors = builtin[size_t(preferences_.theme - 3)].second;
            qApp->setStyleSheet(QtThemes::styleSheet(colors));
            iconColor = QColor(QtThemes::hex(colors.text, colors.window));
        } else if (preferences_.theme == 0) {
            const auto colors = QtThemes::light();
            qApp->setStyleSheet(QtThemes::styleSheet(colors));
            iconColor = QColor(QtThemes::hex(colors.text, colors.window));
        } else if (preferences_.theme == 1) {
            const auto colors = QtThemes::dark();
            qApp->setStyleSheet(QtThemes::styleSheet(colors));
            iconColor = QColor(QtThemes::hex(colors.text, colors.window));
        } else {
            qApp->setStyleSheet({});
        }
        sceneToolIconColor_ = iconColor;
        for (int i = 0; i < int(sceneToolActions_.size()); ++i) {
            if (sceneToolActions_[size_t(i)]) {
                sceneToolActions_[size_t(i)]->setIcon(sceneToolIcon(i, sceneToolIconColor_));
            }
        }
    }
    void editorPreferences() {
        if (editQtPreferences(
                this,
                preferences_,
                {engineDataRoot / "Themes", std::filesystem::current_path() / "Themes"})) {
            applyPreferences();
            autosaveClock_.restart();
            log("Saved Qt editor preferences.");
        }
    }
    void discordSettings() {
        if (assetRoot_.empty()) {
            QMessageBox::information(this, "Discord RPC", "Open a project or level first.");
            return;
        }
        AssetManager assets;
        assets.root = assetRoot_;
        DiscordSettings settings;
        settings.load(assets);
        if (!settings.error.empty()) {
            QMessageBox::warning(
                this, "Discord RPC settings", QString::fromStdString(settings.error));
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle("Project Discord RPC settings");
        auto* layout = new QVBoxLayout(&dialog);
        auto* enabled = new QCheckBox("Enable Discord Rich Presence for this project");
        enabled->setChecked(settings.enabled);
        // The runtime reads the setting when Play starts, like the legacy window.
        enabled->setEnabled(!play_.active());
        layout->addWidget(enabled);
        auto* note = new QLabel(
            "Project opt-in, disabled by default. Requires the Discord desktop client. Scripts set DiscordRPC fields and call refresh() during Play; activity clears when Play stops. The setting is read when Play starts, so it cannot change while Play is running.");
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            try {
                settings.enabled = enabled->isChecked();
                settings.save(assets);
                dialog.accept();
            } catch (const std::exception& error) {
                QMessageBox::warning(
                    &dialog, "Cannot save Discord settings", QString::fromUtf8(error.what()));
            }
        });
        dialog.exec();
    }
    // Authoring writes the edit scene. While Play runs, `world_` is the runtime
    // scene (possibly another level after a script-driven transition), so
    // authoring operations refuse to run until Play is stopped.
    bool requireEditScene(const char* action) {
        if (play_.active()) {
            log(QString("Stop Play before %1: the Play level is not the edit level.")
                    .arg(QString::fromUtf8(action)));
            return false;
        }
        if (!editingPrefab_.empty()) {
            log(QString("Exit prefab mode before %1: the Level view shows the prefab, not the active level.")
                    .arg(QString::fromUtf8(action)));
            return false;
        }
        return true;
    }
    // Prefab mode: the level is parked in prefabLevel_ and world_ holds only the
    // prefab, so the Hierarchy, Scene, Inspector, Undo and Create all edit the
    // prefab. Save (Ctrl+S) writes it and refreshes the parked level's instances.
    void editPrefab(const std::string& relative) {
        if (!editingPrefab_.empty()) {
            log("Save or exit the current prefab first.");
            return;
        }
        if (!requireEditScene("editing a prefab") || !components_ ||
            !components_->confirmPending()) {
            return;
        }
        try {
            AssetManager assets;
            assets.root = assetRoot_;
            auto loaded = Prefabs::load(assets, relative, scene_->meshes());
            const auto prefabRoot = Prefabs::root(*loaded); // Validated before parking the level.
            scene_->cancelManipulation();
            prefabLevel_ = world_.snapshot();
            prefabLevelSelection_ = selected_;
            prefabLevelSelectionBatch_ = selection_;
            prefabLevelCamera_ = scene_->camera();
            prefabHistory_ = std::move(history_);
            world_.adopt(std::move(*loaded));
            editingPrefab_ = relative; // From here exitPrefabMode() restores the level.
            selected_ = prefabRoot;
            selection_ = {selected_};
            history_ = std::make_unique<EditorHistory>(world_, selected_);
            editingPrefab_ = relative;
            prefabSavedSignature_ = sceneSignature(world_);
            auto camera = scene_->camera();
            camera.focus(world_.get<Transform>(selected_).position, 3);
            scene_->setCamera(camera);
            dirty_ = false;
            updateTitle();
            rebuildHierarchy();
            refreshInspector();
            updateViews();
            log("Editing prefab " + QString::fromStdString(relative) +
                ": Save (Ctrl+S) updates its instances in the level; File -> Exit prefab mode "
                "returns to the level.");
        } catch (const std::exception& error) {
            if (!editingPrefab_.empty()) {
                exitPrefabMode(false);
            }
            QMessageBox::warning(this, "Cannot edit prefab", QString::fromUtf8(error.what()));
        }
    }
    bool savePrefab() {
        if (editingPrefab_.empty() || !prefabLevel_) {
            return false;
        }
        if (components_ && !components_->confirmPending()) {
            return false;
        }
        try {
            AssetManager assets;
            assets.root = assetRoot_;
            Prefabs::save(assets, editingPrefab_, world_, Prefabs::root(world_), scene_->meshes());
            Prefabs::refresh(assets, editingPrefab_, *prefabLevel_, scene_->meshes());
            prefabSavedSignature_ = sceneSignature(world_);
            dirty_ = false;
            updateTitle();
            log("Saved prefab " + QString::fromStdString(editingPrefab_) +
                " and updated its instances in the level (save the level to keep them).");
            return true;
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Save prefab failed", QString::fromUtf8(error.what()));
            return false;
        }
    }
    // Restores the parked level. Unsaved prefab edits are confirmed first.
    bool exitPrefabMode(bool confirmUnsaved) {
        if (editingPrefab_.empty()) {
            return true;
        }
        if (!prefabLevel_) {
            return false;
        }
        if (components_ && !components_->confirmPending()) {
            return false;
        }
        if (confirmUnsaved && documentDirty()) {
            const auto choice = QMessageBox::question(
                this,
                "Unsaved prefab",
                "Save prefab changes before leaving prefab mode?",
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
                QMessageBox::Save);
            if (choice == QMessageBox::Cancel) {
                return false;
            }
            if (choice == QMessageBox::Save && !savePrefab()) {
                return false;
            }
        }
        scene_->cancelManipulation();
        world_.adopt(std::move(*prefabLevel_));
        prefabLevel_.reset();
        selected_ = prefabLevelSelection_;
        selection_ = prefabLevelSelectionBatch_;
        scene_->setCamera(prefabLevelCamera_);
        history_ = std::move(prefabHistory_);
        if (history_) {
            history_->commit(world_, selected_); // Baseline: instances may have refreshed.
        }
        editingPrefab_.clear();
        prefabSavedSignature_.clear();
        dirty_ = documentDirty();
        updateTitle();
        rebuildHierarchy();
        refreshInspector();
        updateViews();
        return true;
    }
    // Objects created while editing a prefab join its root, so they are saved
    // with it; top-level objects would make the prefab invalid (two roots).
    void adoptIntoEditingPrefab(Entity entity) {
        if (editingPrefab_.empty() || !world_.alive(entity) ||
            getParent(world_, entity) != Entity{}) {
            return;
        }
        try {
            if (!::setParent(world_, entity, Prefabs::root(world_))) {
                throw std::runtime_error("Cannot add the new object to the prefab root");
            }
        } catch (const std::exception& error) {
            log(QString::fromUtf8(error.what()));
        }
    }
    bool saveProject() {
        if (projectFile_.empty()) {
            return saveScene(false);
        }
        if (!saveScene(false)) {
            return false;
        }
        try {
            const auto directory =
                assetRoot_.lexically_relative(projectFile_.parent_path()).generic_string();
            const auto document =
                ProjectIO::encode(world_, source_, scene_->camera(), scene_->meshes(), directory);
            ProjectIO::Loaded checked;
            ProjectIO::decode(document, checked, scene_->meshes());
            writeJsonFile(projectFile_, parseJson(document));
            log("Saved project and active level.");
            return true;
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Cannot save project", QString::fromUtf8(error.what()));
            return false;
        }
    }
    void saveProjectAs() {
        if (!requireEditScene("copying the project")) {
            return;
        }
        if (projectFile_.empty()) {
            QMessageBox::information(
                this,
                "Save Project As",
                "Open or create a project first. Level Save As is available for standalone levels.");
            return;
        }
        if (!components_->confirmPending()) {
            return;
        }
        const auto selected = QFileDialog::getSaveFileName(
            this, "Save Project As", {}, "LegacyEngine project (*.legacy)");
        if (selected.isEmpty()) {
            return;
        }
        try {
            const auto sourceProject = std::filesystem::canonical(projectFile_);
            const auto sourceRoot = sourceProject.parent_path();
            const auto chosen =
                std::filesystem::absolute(std::filesystem::u8path(selected.toStdString()));
            const auto leaf = chosen.extension() == ".legacy" ? chosen.stem().u8string()
                                                              : chosen.filename().u8string();
            const auto target = std::filesystem::weakly_canonical(
                chosen.parent_path() / std::filesystem::u8path(ProjectCreation::safeName(leaf)));
            const auto nested = target.lexically_relative(sourceRoot);
            if (!nested.empty() && *nested.begin() != "..") {
                throw std::runtime_error("Choose a location outside the source project");
            }
            const auto active = file_.lexically_relative(sourceRoot);
            const bool copyActiveLevel =
                file_.extension() == ".level" && !active.empty() && *active.begin() != "..";
            auto copiedActive = copyActiveLevel ? active : std::filesystem::path{};
            const auto copiedProject = ProjectCreation::create(chosen, [&](const auto& project) {
                const auto destination = project.parent_path();
                for (std::filesystem::recursive_directory_iterator it(sourceRoot), end; it != end;
                     ++it) {
                    const auto relative = it->path().lexically_relative(sourceRoot);
                    if (*relative.begin() == "Backups") {
                        if (it->is_directory()) {
                            it.disable_recursion_pending();
                        }
                        continue;
                    }
                    if (it->is_symlink()) {
                        throw std::runtime_error("Project copy does not follow symbolic links: " +
                                                 it->path().u8string());
                    }
                    if (it->path() == sourceProject) {
                        continue;
                    }
                    if (it->is_directory()) {
                        std::filesystem::create_directories(destination / relative);
                    } else if (it->is_regular_file()) {
                        std::filesystem::copy_file(it->path(), destination / relative);
                    } else {
                        throw std::runtime_error("Unsupported entry in project copy");
                    }
                }
                // Normalize custom asset-root references to the new Assets folder.
                if (std::filesystem::weakly_canonical(assetRoot_) !=
                    std::filesystem::weakly_canonical(sourceRoot / "Assets")) {
                    AssetManager assets;
                    assets.root = assetRoot_;
                    assets.copyTo(destination / "Assets");
                }
                std::string error;
                if (!ProjectIO::save(project.u8string(),
                                     world_,
                                     source_,
                                     scene_->camera(),
                                     scene_->meshes(),
                                     error)) {
                    throw std::runtime_error(error);
                }
                if (!copyActiveLevel && file_.extension() == ".level") {
                    LevelSystem registry(scene_->meshes());
                    registry.setRoot(destination / "Assets");
                    if (!registry.error.empty()) {
                        throw std::runtime_error(registry.error);
                    }
                    std::string name = "Current";
                    for (unsigned n = 2;
                         std::filesystem::exists(destination / "Assets" / LevelSystem::path(name));
                         ++n) {
                        name = "Current" + std::to_string(n);
                    }
                    registry.save(name, world_, source_, scene_->camera());
                    copiedActive = std::filesystem::path("Assets") / LevelSystem::path(name);
                }
                if (copyActiveLevel) {
                    const auto output = destination / active;
                    const auto directory = (destination / "Assets")
                                               .lexically_relative(output.parent_path())
                                               .generic_string();
                    writeJsonFile(
                        output,
                        parseJson(ProjectIO::encode(
                            world_, source_, scene_->camera(), scene_->meshes(), directory)));
                }
            });
            if (openScene(QString::fromStdString(copiedProject.u8string()), true) &&
                !copiedActive.empty()) {
                openScene(
                    QString::fromStdString((copiedProject.parent_path() / copiedActive).u8string()),
                    true);
            }
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Cannot copy project", QString::fromUtf8(error.what()));
        }
    }
    void backupCurrentProject() {
        if (projectFile_.empty()) {
            QMessageBox::information(this, "Project backup", "Open or create a project first.");
            return;
        }
        if (!saveProject()) {
            return;
        }
        try {
            log("Backup created: " +
                QString::fromStdString(backupProject(projectFile_).u8string()));
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Backup failed", QString::fromUtf8(error.what()));
        }
    }
    std::pair<std::filesystem::path, std::size_t>
    repairProjectDocuments(const std::filesystem::path& project,
                           std::filesystem::path assetsRoot,
                           bool recoverProjectDocument,
                           const std::filesystem::path& existingBackup = {}) {
        const auto backup = existingBackup.empty() ? backupProject(project) : existingBackup;
        if (recoverProjectDocument) {
            std::string assetDirectory, error;
            if (!::fixProjectFile(project, scene_->meshes(), assetDirectory, error)) {
                throw std::runtime_error("Project document could not be repaired: " + error);
            }
            assetsRoot =
                project.parent_path() /
                std::filesystem::u8path(assetDirectory.empty() ? "Assets" : assetDirectory);
        }
        AssetManager assets;
        assets.root = std::move(assetsRoot);
        const auto repairedAssets =
            fixProjectAssets(assets, scene_->meshes(), recoverProjectDocument);
        return {backup, repairedAssets};
    }
    bool repairRecentProject(const QString& pathText) {
        const auto project = std::filesystem::absolute(
            std::filesystem::u8path(pathText.toStdString())).lexically_normal();
        if (AssetManager::extension(project) != ".legacy" ||
            !std::filesystem::is_regular_file(project)) {
            QMessageBox::warning(this,
                                 "Fix project failed",
                                 "Choose an existing LegacyEngine project from the recent list.");
            return false;
        }
        if (QMessageBox::question(
                this,
                "Repair recent project?",
                "Create a full project backup, recover invalid authored properties in the project "
                "document, then run the existing repair on supported .level and .prefab assets? "
                "Corrupt or unsupported document envelopes cannot be guessed at. Repair is not "
                "undoable with level Undo.",
                QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Yes) {
            return false;
        }
        try {
            const bool sameProject =
                !projectFile_.empty() &&
                std::filesystem::weakly_canonical(project) ==
                    std::filesystem::weakly_canonical(projectFile_);
            const auto backup = backupProject(project);
            if (sameProject) {
                if (play_.active()) {
                    stopPlay();
                }
                if (!exitPrefabMode(true) || !saveProject()) {
                    return false;
                }
            }
            const auto repaired = repairProjectDocuments(project, {}, true, backup);
            QMessageBox::information(
                this,
                "Repair complete",
                QString("Project recovery finished. Repaired %1 level/prefab asset document(s).\n\n"
                        "Backup: %2")
                    .arg(qulonglong(repaired.second))
                    .arg(QString::fromStdString(repaired.first.u8string())));
            if (levels_ && sameProject) {
                levels_->refreshLevels();
            }
            return true;
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Fix project failed", QString::fromUtf8(error.what()));
            return false;
        }
    }
    void repairProject() {
        if (projectFile_.empty()) {
            QMessageBox::information(this, "Fix project", "Open or create a project first.");
            return;
        }
        if (QMessageBox::question(
                this,
                "Fix project?",
                "Save the current document, create a full project backup, then validate and rewrite level/prefab asset documents? This cannot be undone with level Undo.",
                QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }
        if (!saveProject()) {
            return;
        }
        try {
            const auto repaired = repairProjectDocuments(projectFile_, assetRoot_, false);
            log("Project asset repair finished (" + QString::number(qulonglong(repaired.second)) +
                " changed). Backup: " + QString::fromStdString(repaired.first.u8string()));
            levels_->refreshLevels();
        } catch (const std::exception& error) {
            QMessageBox::warning(this, "Fix project failed", QString::fromUtf8(error.what()));
        }
    }
    void closeProject() {
        if (play_.active()) {
            stopPlay();
        }
        if (!exitPrefabMode(true)) {
            return;
        }
        if (!confirmDiscard()) {
            return;
        }
        scene_->cancelManipulation();
        World empty;
        world_.adopt(std::move(empty));
        clipboard_.clear();
        selected_ = {};
        source_.clear();
        file_.clear();
        projectFile_.clear();
        assetRoot_.clear();
        scene_->setAssetRoot({});
        gameView_->setAssetRoot({});
        scene_->setCamera(OrbitCamera{});
        levels_->setRoot({});
        LayerSettings::names = {};
        LayerSettings::names[0] = "Default";
        LayerSettings::collisions.fill(~0u);
        TagSettings::names = {"Untagged"};
        rendering_ = {};
        TextureQuality::project = 0;
        TextureQuality::compression = false;
        rendering_.applyBudget();
        applyShadowSettings();
        history_ = std::make_unique<EditorHistory>(world_);
        savedSignature_ = projectContentState(world_, source_, scene_->camera());
        dirty_ = false;
        setAssetRoot(QDir::currentPath());
        updateTitle();
        rebuildHierarchy();
        autosaveClock_.restart();
        showProjectLauncher();
    }
    void inputSettings() {
        if (assetRoot_.empty()) {
            QMessageBox::information(
                this, "Project Input Mapping", "Open a project or level first.");
            return;
        }
        AssetManager assets;
        assets.root = assetRoot_;
        if (editQtInputBindings(this, assets)) {
            log("Saved project input mapping (separate from level undo).");
        }
    }
    void registrySettings(bool tags) {
        if (assetRoot_.empty()) {
            QMessageBox::information(this, "Project settings", "Open a project or level first.");
            return;
        }
        AssetManager assets;
        assets.root = assetRoot_;
        if (editQtRegistry(this, assets, tags)) {
            updateViews();
            log(tags ? "Saved project tags." : "Saved project layers and collisions.");
        }
    }
    // Context menu of both asset panels: folder commands on folders and on
    // empty space (there for the Assets panel's current folder), asset commands
    // on files.
    void showAssetMenu(QAbstractItemView& view, const QPoint& point) {
        const auto index = view.indexAt(point);
        if (!index.isValid() || files_->isDir(index)) {
            QMenu menu(this);
            auto* create = menu.addMenu("Create");
            const char* kinds[]{"Folder…",
                                "Luau script…",
                                "Text file…",
                                "Material…",
                                "Prefab from primary subtree…"};
            for (int kind = 0; kind < 5; ++kind) {
                create->addAction(QString::fromUtf8(kinds[kind]), this, [this, index, kind] {
                    createAsset(kind, index.isValid() ? index : assets_->rootIndex());
                });
            }
            menu.addAction("Import files here…", this, [this, index] {
                importAssets(false, index.isValid() ? index : assets_->rootIndex());
            });
            menu.addAction("Import folder here…", this, [this, index] {
                importAssets(true, index.isValid() ? index : assets_->rootIndex());
            });
            if (index.isValid()) {
                menu.addSeparator();
                menu.addAction(
                    "Rename folder…", this, [this, index] { moveAssetFolder(index, true); });
                menu.addAction(
                    "Move folder…", this, [this, index] { moveAssetFolder(index, false); });
                menu.addAction("Find reference candidates…", this, [this, index] {
                    showAssetReferences(index);
                });
                menu.addAction(
                    "Move folder to Trash…", this, [this, index] { trashAssetFolder(index); });
            }
            menu.exec(view.viewport()->mapToGlobal(point));
            return;
        }
        const auto path = std::filesystem::u8path(files_->filePath(index).toStdString());
        const auto relative =
            assetRoot_.empty()
                ? path.filename().generic_string()
                : path.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
        QMenu menu(this);
        menu.addAction("Open viewer / editor…", this, [this, index] { openAsset(index); });
        if (modelAsset(relative)) {
            menu.addAction(
                "Model import settings…", this, [this, index] { editModelImportSettings(index); });
        }
        if (sourceModelAsset(relative)) {
            menu.addAction("Convert to new .lemesh…", this, [this, index] { convertAsset(index); });
        }
        if (Prefabs::asset(relative) || modelAsset(relative)) {
            menu.addAction("Place in level", this, [this, index] { openAsset(index, true); });
        }
        if (Prefabs::asset(relative)) {
            menu.addAction("Edit prefab…", this, [this, relative] { editPrefab(relative); });
        }
        if (materialAsset(relative)) {
            menu.addAction(
                "Assign to selected mesh", this, [this, index] { openAsset(index, true); });
        }
        menu.addSeparator();
        menu.addAction("Rename file…", this, [this, index] { moveAssetFile(index, true); });
        menu.addAction("Move file…", this, [this, index] { moveAssetFile(index, false); });
        menu.addSeparator();
        menu.addAction(
            "Find reference candidates…", this, [this, index] { showAssetReferences(index); });
        menu.addAction("Move file to Trash…", this, [this, index] { trashAsset(index); });
        menu.exec(view.viewport()->mapToGlobal(point));
    }
    void chooseAssets() {
        const auto folder = QFileDialog::getExistingDirectory(this, "Browse assets (read-only)");
        if (folder.isEmpty()) {
            return;
        }
        setAssetRoot(folder);
        log("Browsing read-only: " + folder);
    }

  public:
    QtEditor() {
        preferences_.load();
        history_ = std::make_unique<EditorHistory>(world_);
        setWindowTitle("LegacyEngine Qt — experimental editor");
        setDockOptions(AnimatedDocks | AllowNestedDocks | AllowTabbedDocks);
        // Panels as in the reference editor, their tabs along the top edge.
        // Hierarchy fills the left above the Project panel; the Project panel
        // runs under Hierarchy and the Scene/Game tabs up to the Inspector,
        // which keeps the whole height on the right. Every divider between the
        // panels is draggable, and so is the one inside the Project panel.
        // The bottom panel spans the full width of the window, under the
        // Hierarchy, the Scene/Game tabs and the Inspector, as in the reference
        // layout.
        setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
        setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
        setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
        scene_ = new QtSceneView(world_, this);
        // The Game view previews the active game camera while editing and shows
        // the game while Play is routed to it. Its own camera only serves scenes
        // without a Camera; updateViews() keeps it equal to the Scene view's.
        gamePage_ = new QWidget;
        gamePage_->setObjectName("qtGamePage");
        auto* gameLayout = new QVBoxLayout(gamePage_);
        gameLayout->setContentsMargins(0, 0, 0, 0);
        gameLayout->setSpacing(0);
        gameHint_ = new QLabel;
        gameHint_->setObjectName("qtGameHint");
        gameHint_->setWordWrap(true);
        gameLayout->addWidget(gameHint_);
        gameView_ = new QtSceneView(world_, gamePage_);
        gameView_->installEventFilter(this);
        configureGameView(*gameView_);
        gameLayout->addWidget(gameView_, 1);
        updateGameHint();
        // The Scene/Game tabs are the elastic part of the window: they ask for
        // no more than their minimum size, so the panels keep their default
        // share when the window is first laid out and the tabs take the rest.
        struct Center : QTabWidget {
            QSize sizeHint() const override {
                return minimumSizeHint();
            }
        };
        center_ = new Center;
        center_->setObjectName("qtCenter");
        center_->setAccessibleName("Level and Game tabs");
        center_->setDocumentMode(true);
        center_->addTab(scene_, "Level");
        center_->addTab(gamePage_, "Game");
        setCentralWidget(center_);
        connect(center_, &QTabWidget::currentChanged, this, [this](int) { updateViews(); });
        playTarget_ = PlayTarget(
            std::clamp(QSettings().value("play/target", int(PlayTarget::GameTab)).toInt(),
                       int(PlayTarget::GameTab),
                       int(PlayTarget::SeparateWindow)));
        hierarchy_ = new QTreeWidget;
        hierarchy_->setHeaderLabel("Level objects");
        hierarchy_->setAccessibleName("Hierarchy");
        hierarchy_->setAccessibleDescription(
            "The objects in the level. Up and Down move the selection; Delete "
            "removes it; the Inspector edits the selected object.");
        hierarchy_->setSelectionMode(QAbstractItemView::ExtendedSelection);
        dock("Hierarchy", "qtHierarchy", hierarchy_, Qt::LeftDockWidgetArea);
        inspector_ = new QWidget;
        inspector_->setMinimumHeight(210);
        auto* inspectorLayout = new QVBoxLayout(inspector_);
        inspectorLayout->setContentsMargins(8, 8, 8, 6);
        inspectorLayout->setSpacing(6);
        objectInspector_ = new QWidget(inspector_);
        auto* objectLayout = new QVBoxLayout(objectInspector_);
        objectLayout->setContentsMargins(0, 0, 0, 4);
        auto* selectionHelp = new QLabel(
            "The Inspector edits the primary object. Viewport handles transform the selected group.");
        selectionHelp->setWordWrap(true);
        objectLayout->addWidget(selectionHelp);
        name_ = new QLineEdit;
        name_->setAccessibleName("Object name");
        auto* nameForm = new QFormLayout;
        nameForm->addRow("Name", name_);
        objectLayout->addLayout(nameForm);
        auto* transformGroup = new QGroupBox("Transform", objectInspector_);
        auto* transformGrid = new QGridLayout(transformGroup);
        transformGrid->setContentsMargins(8, 14, 8, 8);
        transformGrid->addWidget(new QLabel, 0, 0);
        const char* axes[]{"X", "Y", "Z"};
        for (int axis = 0; axis < 3; ++axis) {
            auto* label = new QLabel(QString::fromLatin1(axes[axis]));
            label->setAlignment(Qt::AlignCenter);
            transformGrid->addWidget(label, 0, axis + 1);
        }
        const char* groups[]{"Position", "Rotation", "Scale"};
        for (int group = 0; group < 3; ++group) {
            auto* groupLabel = new QLabel(QString::fromLatin1(groups[group]));
            transformGrid->addWidget(groupLabel, group + 1, 0);
            for (int axis = 0; axis < 3; ++axis) {
                const int index = group * 3 + axis;
                auto* spin = new QDoubleSpinBox;
                transform_[index] = spin;
                spin->setAccessibleName(QString("%1 %2")
                                            .arg(QString::fromLatin1(groups[group]),
                                                 QString::fromLatin1(axes[axis])));
                spin->setRange(group == 1 ? -360 : -100000, group == 1 ? 360 : 100000);
                spin->setDecimals(3);
                spin->setSingleStep(group == 1 ? 1 : .1);
                spin->setKeyboardTracking(false);
                transformGrid->addWidget(spin, group + 1, axis + 1);
                connect(spin, &QDoubleSpinBox::editingFinished, this, [this] { applyTransform(); });
                connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] {
                    applyTransform();
                });
            }
        }
        objectLayout->addWidget(transformGroup);
        inspectorLayout->addWidget(objectInspector_);
        components_ = new QtComponentStack(world_, [this] { return scene_->meshes(); }, inspector_);
        components_->onEdited = [this] {
            edited();
            refreshInspector();
        };
        inspectorLayout->addWidget(components_);
        inspectorLayout->addStretch(1);
        auto* inspectorScroll = new QScrollArea;
        inspectorScroll->setObjectName("qtInspectorScroll");
        inspectorScroll->setWidgetResizable(true);
        inspectorScroll->setWidget(inspector_);
        auto* inspectorDock =
            dock("Inspector", "qtInspector", inspectorScroll, Qt::RightDockWidgetArea, true);
        // Keep the unified Inspector readable beside the Scene view.
        inspectorDock->setMinimumWidth(250);
        terrainPanel_ = new QtTerrainPanel(
            this,
            [this]() -> World& { return world_; },
            [this] { return selected_; },
            [this] {
                if (history_) {
                    history_->commit(world_, selected_);
                }
            },
            [this] { terrainEdited(); },
            assetRoot_);
        auto* terrainDock =
            dock("Terrain", "qtTerrain", terrainPanel_, Qt::RightDockWidgetArea, true);
        tabifyDockWidget(findChild<QDockWidget*>("qtInspector"), terrainDock);
        scene_->terrainPick = [this](Vec3 origin, Vec3 direction, Vec3& hit) {
            return terrainPanel_->pick(origin, direction, hit);
        };
        scene_->terrainStroke = [this](Vec3 hit, bool pressed, bool erase) {
            terrainPanel_->stroke(hit, pressed, erase);
        };
        scene_->terrainReleased = [this] { terrainPanel_->release(); };
        scene_->terrainRing = [this](Vec3 hit) { return terrainPanel_->ring(hit); };
        scene_->riverCommit = [this] {
            if (history_) {
                history_->commit(world_, selected_);
            }
        };
        scene_->riverChanged = [this] { terrainEdited(); };
        scene_->terrainEdgeCommit = [this] {
            if (history_) {
                history_->commit(world_, selected_);
            }
        };
        scene_->terrainEdgeFinished = [this] {
            if (history_) {
                history_->commit(world_, selected_);
            }
            terrainEdited();
            terrainPanel_->refresh();
        };
        play_.configure(world_, assetRoot_, scene_->meshes(), assetRoot_.parent_path());
        play_.setLevelPreload([this](LevelSystem::Transition& prepared) {
            return scene_->withCurrentContext([&](Renderer& renderer) {
                if (!assetRoot_.empty()) {
                    renderer.setAssetRoot(assetRoot_);
                }
                return renderer.preloadAssets(prepared.assets);
            });
        });
        play_.setLogger([this](const std::string& text) { log(QString::fromUtf8(text.c_str())); });
        play_.setMouseLock([this](bool locked) {
            auto* view = playView();
            if (!view) {
                return false;
            }
            if (locked) {
                view->beginPlayCapture();
            } else {
                view->endPlayCapture();
            }
            return true;
        });
        scene_->setPlayMode(&play_);
        // The editor viewport shows the editor camera while the detached Game
        // window renders the game.
        scene_->playCamera =
            [this](Mat4& vp, Vec3& eye, const CameraEffects** effects, std::uint64_t& key) {
                return !gameView_ && playCamera(vp, eye, effects, key);
            };
        findChild<QDockWidget*>("qtInspector")->raise();

        files_ = new QFileSystemModel(this);
        files_->setIconProvider(new QtAssetIconProvider);
        files_->setReadOnly(true);
        files_->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
        // Project: the folder tree on the left and, on the right, the contents
        // of the folder chosen there with a search field above them.
        projectTree_ = new QTreeView;
        projectTree_->setObjectName("qtProjectTree");
        projectTree_->setAccessibleName("Project folders");
        projectTree_->setModel(files_);
        projectTree_->setHeaderHidden(true);
        projectTree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        projectTree_->setDragEnabled(false);
        projectTree_->setAcceptDrops(false);
        projectTree_->setContextMenuPolicy(Qt::CustomContextMenu);
        projectTree_->setToolTip(
            "Project folders. Click a folder to show its contents on the right.");
        connect(projectTree_, &QTreeView::clicked, this, [this](const QModelIndex& index) {
            if (files_->isDir(index)) {
                browseAsset(index);
            } else {
                revealAsset(index);
            }
        });
        connect(projectTree_, &QTreeView::activated, this, [this](const QModelIndex& index) {
            if (!files_->isDir(index)) {
                openAsset(index);
            }
        });
        connect(projectTree_,
                &QWidget::customContextMenuRequested,
                this,
                [this](const QPoint& point) { showAssetMenu(*projectTree_, point); });
        auto* contents = new QWidget;
        auto* contentsLayout = new QVBoxLayout(contents);
        contentsLayout->setContentsMargins(4, 4, 4, 4);
        contentsLayout->setSpacing(4);
        auto* pathRow = new QHBoxLayout;
        assetUp_ = new QToolButton;
        assetUp_->setObjectName("qtAssetsUp");
        assetUp_->setText("Up");
        assetUp_->setToolTip("Show the parent folder (Alt+Up).");
        assetUp_->setAutoRaise(true);
        pathRow->addWidget(assetUp_);
        assetPath_ = new QLabel;
        assetPath_->setObjectName("qtAssetsPath");
        assetPath_->setSizePolicy(QSizePolicy::Ignored,
                                  QSizePolicy::Preferred); // Never widens the panel.
        pathRow->addWidget(assetPath_, 1);
        assetSearch_ = new QLineEdit;
        assetSearch_->setObjectName("qtAssetSearch");
        assetSearch_->setAccessibleName("Search assets");
        assetSearch_->setPlaceholderText("Search");
        assetSearch_->setClearButtonEnabled(true);
        assetSearch_->setToolTip(
            "Show only the items in this folder whose names contain the text (Ctrl+F).");
        pathRow->addWidget(assetSearch_, 2);
        contentsLayout->addLayout(pathRow);
        assets_ = new QListView;
        assets_->setObjectName("qtAssetsView");
        assets_->setAccessibleName("Assets");
        assets_->setModel(files_);
        assets_->setViewMode(QListView::IconMode);
        assets_->setMovement(QListView::Static);
        assets_->setWordWrap(true);
        assets_->setSpacing(8);
        assets_->setIconSize(QSize(40, 40));
        assets_->setGridSize(QSize(104, 86));
        assets_->setUniformItemSizes(true);
        assets_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        assets_->setDragEnabled(false);
        assets_->setAcceptDrops(false);
        assets_->setContextMenuPolicy(Qt::CustomContextMenu);
        contentsLayout->addWidget(assets_, 1);
        auto* projectSplit = new QSplitter(Qt::Horizontal);
        projectSplit->setObjectName("qtProjectSplit");
        projectSplit->setChildrenCollapsible(false);
        projectSplit->addWidget(projectTree_);
        projectSplit->addWidget(contents);
        // The folder tree keeps its width; the contents take the rest.
        projectSplit->setStretchFactor(0, 0);
        projectSplit->setStretchFactor(1, 1);
        projectSplit->setSizes({190, 610});
        auto* projectDock = dock("Project", "qtProject", projectSplit, Qt::BottomDockWidgetArea);
        setAssetRoot(QDir::currentPath());
        connect(assetUp_, &QToolButton::clicked, this, [this] {
            browseAsset(assets_->rootIndex().parent());
        });
        auto* assetUp = new QShortcut(QKeySequence("Alt+Up"), assets_);
        assetUp->setContext(Qt::WidgetWithChildrenShortcut);
        connect(assetUp, &QShortcut::activated, this, [this] {
            browseAsset(assets_->rootIndex().parent());
        });
        // The search shortcut belongs to the Project panel, like the other
        // panel shortcuts; it does not take the key from other panels.
        auto* assetFind = new QShortcut(QKeySequence("Ctrl+F"), projectDock);
        assetFind->setContext(Qt::WidgetWithChildrenShortcut);
        connect(assetFind, &QShortcut::activated, this, [this] {
            assetSearch_->setFocus(Qt::ShortcutFocusReason);
            assetSearch_->selectAll();
        });
        connect(assetSearch_, &QLineEdit::textChanged, this, [this] { filterAssets(); });
        connect(assets_, &QAbstractItemView::doubleClicked, this, &QtEditor::openAssetItem);
        // Enter opens the current item, as a double-click does.
        for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
            auto* enter = new QShortcut(QKeySequence(key), assets_);
            // Only while the assets have the focus: Enter belongs to a
            // button or a field that has it.
            enter->setContext(Qt::WidgetWithChildrenShortcut);
            connect(enter, &QShortcut::activated, this, [this] {
                openAssetItem(assets_->currentIndex());
            });
        }
        connect(assets_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
            showAssetMenu(*assets_, point);
        });
        assets_->setToolTip(
            "Contents of the folder chosen in the folder tree. Double-click, or press Enter, to open an explicit viewer/editor; double-click a folder, or press Enter, to open it. Right-click models/prefabs to place; materials to assign. No model/prefab thumbnails are generated.");
        console_ = new QPlainTextEdit;
        console_->setAccessibleName("Console");
        console_->setReadOnly(true);
        console_->setMaximumBlockCount(1000);
        auto* consoleDock = dock("Console", "qtConsole", console_, Qt::BottomDockWidgetArea);
        tabifyDockWidget(projectDock, consoleDock);
        projectDock->raise();
        scene_->reportError = [this](const QString& message) { log("Viewport: " + message); };
        // The renderer's nested light/skybox/surface scopes report through this.
        activeProfiler = &profiler_;
        profilerDock_ = new QtProfilerDock(profiler_, this);
        profilerDock_->sample = [this](QtProfilerDock::Snapshot& snapshot) {
            sampleProfiler(snapshot);
        };
        profilerDock_->cdlodEnabled->setChecked(Terrains::cdlodEnabled);
        profilerDock_->cdlodTimers->setChecked(Terrains::cdlodTimers);
        connect(profilerDock_->cdlodEnabled, &QCheckBox::toggled, this, [](bool enabled) {
            Terrains::cdlodEnabled = enabled;
        });
        connect(profilerDock_->cdlodTimers, &QCheckBox::toggled, this, [](bool enabled) {
            Terrains::cdlodTimers = enabled;
        });
        addDockWidget(Qt::BottomDockWidgetArea, profilerDock_);
        tabifyDockWidget(projectDock, profilerDock_);
        profilerDock_->hide();
        // Tabifying a dock puts it on top, so the Project tab is raised again.
        projectDock->raise();
        scene_->profiler = &profiler_;
        scene_->framePainted = [this] { paintEnded_ = FrameProfiler::Clock::now(); };

        levels_ = new QtLevelsPanel([this] { return scene_->meshes(); });
        levels_->onOpen = [this](const QString& path) { openScene(path); };
        levels_->onMessage = [this](const QString& message) { log(message); };
        auto* levelsDock = dock("Levels", "qtLevels", levels_, Qt::LeftDockWidgetArea);
        tabifyDockWidget(findChild<QDockWidget*>("qtHierarchy"), levelsDock);
        findChild<QDockWidget*>("qtHierarchy")->raise();
        auto* file = menuBar()->addMenu("&File");
        // Project and level commands wait while the Level holds a prefab.
        auto projectAction = [this](QMenu* menu, const QString& text, auto slot) {
            auto* action = menu->addAction(text, this, slot);
            projectActions_.push_back(action);
            return action;
        };
        projectAction(file, "New Project...", [this] { newProject(); });
        auto* openProjectAction =
            projectAction(file, "Open Project...", [this] { openProject(); });
        openProjectAction->setToolTip("Open the in-app Projects window.");
        auto* saveProjectAction = projectAction(file, "Save Project", [this] { saveProject(); });
        saveProjectAction->setShortcut(QKeySequence::Save);
        saveProjectAction->setToolTip("Save the active level and the project file.");
        auto* saveProjectAsAction =
            projectAction(file, "Save Project As...", [this] { saveProjectAs(); });
        saveProjectAsAction->setShortcut(QKeySequence::SaveAs);
        saveProjectAsAction->setToolTip("Save a project copy in a new folder.");
        file->addSeparator();
        saveAction_ = file->addAction("Save Level", this, [this] { saveScene(false); });
        saveAction_->setToolTip("Save the active level.");
        auto* openLevel = file->addAction("Open Level...", this, [this] { openScene(); });
        openLevel->setShortcut(QKeySequence::Open);
        openLevel->setToolTip("Open a level document.");
        auto* saveLevelAs =
            file->addAction("Save Level As...", this, [this] { saveScene(true); });
        projectActions_.push_back(saveAction_);
        projectActions_.push_back(saveLevelAs);
        projectActions_.push_back(openLevel);
        file->addSeparator();
        projectAction(file, "Backup project...", [this] { backupCurrentProject(); });
        projectAction(file, "Fix project...", [this] { repairProject(); });
        projectAction(file, "Close project", [this] { closeProject(); });
        exitPrefabAction_ =
            file->addAction("Exit prefab mode", this, [this] { exitPrefabMode(true); });
        exitPrefabAction_->setVisible(false);

        auto* edit = menuBar()->addMenu("&Edit");
        undo_ = edit->addAction("Undo", this, [this] { undoRedo(false); });
        undo_->setShortcut(QKeySequence::Undo);
        redo_ = edit->addAction("Redo", this, [this] { undoRedo(true); });
        redo_->setShortcuts({QKeySequence::Redo, QKeySequence("Ctrl+Shift+Z")});
        auto* copy = edit->addAction("Copy GameObject", this, [this] { copySelection(); });
        auto* paste = edit->addAction("Paste GameObject", this, [this] { pasteSelection(); });
        // Keep standard text copy/paste in Inspector/JSON fields untouched.
        for (QWidget* target : {static_cast<QWidget*>(hierarchy_), static_cast<QWidget*>(scene_)}) {
            auto* copyShortcut = new QShortcut(QKeySequence::Copy, target);
            copyShortcut->setContext(Qt::WidgetWithChildrenShortcut);
            connect(copyShortcut, &QShortcut::activated, copy, &QAction::trigger);
            auto* pasteShortcut = new QShortcut(QKeySequence::Paste, target);
            pasteShortcut->setContext(Qt::WidgetWithChildrenShortcut);
            connect(pasteShortcut, &QShortcut::activated, paste, &QAction::trigger);
        }
        auto* duplicate =
            edit->addAction("Duplicate GameObject", this, [this] { duplicateSelection(); });
        duplicate->setShortcut(QKeySequence("Ctrl+D"));
        auto* setParent = edit->addAction("Set Parent", this, [this] { chooseParent(); });
        setParent->setShortcut(QKeySequence("Ctrl+P"));
        detachParentAction_ =
            edit->addAction("Detach Parent", this, [this] { unparentHierarchySelection(); });
        updateEditActionState();

        auto* assetMenu = menuBar()->addMenu("&Assets");
        auto* createAssets = assetMenu->addMenu("Create");
        const char* assetKinds[]{
            "Folder…", "Luau script…", "Text file…", "Material…", "Prefab from primary subtree…"};
        for (int kind = 0; kind < 5; ++kind) {
            createAssets->addAction(
                QString::fromUtf8(assetKinds[kind]), this, [this, kind] { createAsset(kind); });
        }
        assetMenu->addAction("Import files…", this, [this] { importAssets(false); });
        assetMenu->addAction("Import folder…", this, [this] { importAssets(true); });
        assetMenu->addAction("Restore last trashed asset", this, [this] { restoreTrashedAsset(); });

        auto* projectMenu = menuBar()->addMenu("&Project");
        projectAction(projectMenu, "Rendering settings...", [this] { projectSettings(); });
        projectAction(projectMenu, "Layers...", [this] { registrySettings(false); });
        projectAction(projectMenu, "Tags...", [this] { registrySettings(true); });
        projectAction(projectMenu, "Input Mapping...", [this] { inputSettings(); });
        projectAction(projectMenu, "Discord RPC settings...", [this] { discordSettings(); });
        file->addAction("Choose asset folder (read-only)...", this, [this] { chooseAssets(); });
        file->addAction("Export game…", this, [this] {
            if (!requireEditScene("exporting the game")) {
                return;
            }
            if (assetRoot_.empty()) {
                log("Open a level first to establish its asset root.");
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            QtGameExportDialog dialog(
                this,
                assets,
                assetRoot_,
                std::string{},
                [this](const std::string& levelName) -> std::string {
                    if (levelName.empty()) {
                        return ProjectIO::encode(
                            world_, source_, scene_->camera(), scene_->meshes(), "Assets");
                    }
                    World loaded;
                    std::string script, error;
                    OrbitCamera pose;
                    AssetManager levelAssets;
                    levelAssets.root = assetRoot_;
                    if (!ProjectIO::load(levelAssets.resolve(LevelSystem::path(levelName)).string(),
                                         loaded,
                                         script,
                                         pose,
                                         scene_->meshes(),
                                         error)) {
                        throw std::runtime_error(error);
                    }
                    return ProjectIO::encode(loaded, script, pose, scene_->meshes(), "Assets");
                });
            dialog.exec();
        });
        file->addSeparator();
        file->addAction("Exit", this, [this] { close(); });
        auto* objects = menuBar()->addMenu("&Create");
        const char* names[]{"Plane", "Cube", "Sphere", "Capsule", "Cone"};
        for (int i = 0; i < 5; ++i) {
            const auto label = QString::fromUtf8(names[i]);
            objects->addAction(label, this, [this, i, label] { createPrimitive(i + 1, label); });
        }
        objects->addAction("Animator Controller", this, [this] {
            if (assetRoot_.empty()) {
                log("Open a level first to establish its asset root.");
                return;
            }
            const auto chosen = QFileDialog::getSaveFileName(
                this,
                "New animator controller",
                QString::fromStdString((assetRoot_ / "Animations").u8string()),
                "Animator controller (*.controller)");
            if (chosen.isEmpty()) {
                return;
            }
            const auto relative =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                    .lexically_relative(std::filesystem::weakly_canonical(assetRoot_));
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                log("Choose a path inside this project's Assets folder.");
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            QtAnimatorDialog editor(this, assets, relative.generic_string(), &world_, selected_);
            editor.exec();
            updateViews();
        });
        auto* view = menuBar()->addMenu("&View");
        for (auto* panel : findChildren<QDockWidget*>()) {
            view->addAction(panel->toggleViewAction());
        }
        auto* showFps = view->addAction("Show FPS");
        showFps->setCheckable(true);
        showFps->setToolTip(
            "Frame rate of the viewport in the status bar. The editor viewport repaints on "
            "demand, so the figure is the game's frame rate while Play runs.");
        fpsLabel_ = new QLabel;
        fpsLabel_->hide();
        statusBar()->addPermanentWidget(fpsLabel_);
        fpsTimer_ = new QTimer(this);
        fpsTimer_->setInterval(500);
        fpsFrames_ = scene_->renderedFrames();
        fpsClock_.start();
        connect(fpsTimer_, &QTimer::timeout, this, [this] {
            const auto frames = scene_->renderedFrames();
            const double seconds = fpsClock_.restart() / 1000.;
            const double rate = seconds > 0 ? double(frames - fpsFrames_) / seconds : 0.;
            fpsFrames_ = frames;
            fpsLabel_->setText(play_.active()
                                   ? QString("FPS: %1").arg(rate, 0, 'f', 0)
                                   : QString("FPS: %1 (editor repaints; Play shows the game rate)")
                                         .arg(rate, 0, 'f', 0));
        });
        connect(showFps, &QAction::toggled, this, [this](bool shown) {
            fpsLabel_->setVisible(shown);
            if (shown) {
                fpsFrames_ = scene_->renderedFrames();
                fpsClock_.start();
                fpsTimer_->start();
            } else {
                fpsTimer_->stop();
            }
        });
        particlePanel_ = new QtParticlePanel(scene_);
        particlePanel_->system = [this]() -> ParticleSystem* {
            return world_.alive(selected_) ? world_.tryGet<ParticleSystem>(selected_) : nullptr;
        };
        scene_->installEventFilter(this);
        previewTimer_ = new QTimer(this);
        previewTimer_->setInterval(16);
        connect(previewTimer_, &QTimer::timeout, this, [this] { previewParticles(); });
        updateParticlePreview();
        showNavmesh_ = view->addAction("Show navmesh");
        showNavmesh_->setCheckable(true);
        showNavmesh_->setToolTip(
            "Draw the active level's baked navigation mesh (world-space line edges) over the viewport "
            "while editing. It is shown automatically after a bake.");
        scene_->navigationMesh = [this]() -> const MeshData* {
            return showNavmesh_->isChecked() && navigation_.valid && editingPrefab_.empty()
                       ? &navigation_.debugMesh
                       : nullptr;
        };
        connect(showNavmesh_, &QAction::toggled, this, [this] { updateViews(); });
        auto* gameColliders = view->addAction("Show Game colliders");
        gameColliders->setCheckable(true);
        gameColliders->setChecked(preferences_.gameColliders);
        gameColliders->setToolTip(
            "Debug view while Play runs: every collider is drawn over the game view. "
            "The selected object's collider, vehicle, raycast, decal, audio and camera "
            "are drawn while editing; Editor preferences can show every collider.");
        connect(gameColliders, &QAction::toggled, this, [this](bool enabled) {
            preferences_.gameColliders = enabled;
            applyPreferences();
        });
        view->addAction("Reset layout", this, [this] { resetLayout(); });
        view->addAction("Navigation…", this, [this] {
            if (!requireEditScene("baking a navmesh")) {
                return;
            }
            if (assetRoot_.empty()) {
                log("Open a level first to bake a navmesh.");
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            QtNavigationDialog dialog(
                this, world_, assets, scene_->meshes(), navigation_, file_.stem().string());
            dialog.exec();
            if (navigation_.valid) {
                showNavmesh_->setChecked(true); // Like the legacy window after a bake.
            }
            updateViews();
        });
        view->addAction("Occlusion culling…", this, [this] {
            if (!requireEditScene("baking occlusion")) {
                return;
            }
            if (assetRoot_.empty()) {
                log("Open a level first to bake occlusion.");
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            QtOcclusionDialog dialog(
                this, world_, assets, scene_->meshes(), scene_->renderer(), file_.stem().string());
            dialog.exec();
            updateViews();
        });
        view->addAction("Lighting (bake)…", this, [this] {
            if (!requireEditScene("baking lighting")) {
                return;
            }
            if (assetRoot_.empty() || !history_) {
                log("Open a level first to bake lighting.");
                return;
            }
            AssetManager assets;
            assets.root = assetRoot_;
            QtLightmappingDialog dialog(
                this, world_, assets, scene_->meshes(), *history_, file_.stem().string());
            dialog.exec();
            updateViews();
        });
        auto* game = menuBar()->addMenu("&Game");
        playAction_ = game->addAction("Play", this, [this] { startPlay(); });
        projectActions_.push_back(playAction_);
        playAction_->setShortcut(QKeySequence("F5"));
        pauseAction_ = game->addAction("Pause", this, [this] { togglePause(); });
        pauseAction_->setShortcut(QKeySequence("F6"));
        stopAction_ = game->addAction("Stop", this, [this] { stopPlay(); });
        stopAction_->setShortcut(QKeySequence("F7"));
        pauseAction_->setEnabled(false);
        stopAction_->setEnabled(false);
        game->addSeparator();
        // Where Play shows the game; the choice is remembered between runs.
        playTargets_ = new QActionGroup(this);
        struct Target {
            const char* text;
            PlayTarget target;
            const char* tip;
        };
        const Target targets[]{
            {"Play in Game tab",
             PlayTarget::GameTab,
             "Play switches to the Game tab beside the Level view and runs the game there."},
            {"Play in Level viewport",
             PlayTarget::Viewport,
             "Play runs the game in the editor viewport itself, as in the legacy editor."},
            {"Separate Game window",
             PlayTarget::SeparateWindow,
             "Play opens the game in its own window (F11 or Alt+Enter makes it fullscreen, "
             "closing it stops Play) while the editor viewport keeps its editing controls."}};
        for (const auto& [text, target, tip] : targets) {
            auto* action = game->addAction(QString::fromUtf8(text));
            action->setCheckable(true);
            action->setToolTip(QString::fromUtf8(tip));
            action->setChecked(playTarget_ == target);
            playTargets_->addAction(action);
            connect(action, &QAction::toggled, this, [this, target](bool chosen) {
                if (chosen) {
                    setPlayTarget(target);
                }
            });
        }
        auto* preferencesMenu = menuBar()->addMenu("&Settings");
        preferencesMenu->addAction("Editor preferences...", this, [this] { editorPreferences(); });
        auto* help = menuBar()->addMenu("&Help");
        help->addAction("Documentation", this, [this] { openManual("index.html", "editor.md"); });
        help->addAction("Luau script reference", this, [this] {
            openManual("scripting-reference.html", "scripting-reference.md");
        });
        help->addAction(
            "GitHub", this, [this] { openLink(QUrl("https://github.com/monsef64/LegacyEngine")); });
        help->addSeparator();
        help->addAction("About LegacyEngine", this, [this] {
            QMessageBox::about(
                this,
                "About LegacyEngine",
                QString("LegacyEngine %1\n3D level editor with LuauScript\nQt 6 / OpenGL / Jolt")
                    .arg(QString::fromUtf8(EngineVersion::version)));
        });
        playTimer_ = new QTimer(this);
        playTimer_->setInterval(16);
        connect(playTimer_, &QTimer::timeout, this, [this] { playFrame(); });
        auto* tools = addToolBar("Level tools");
        tools->setObjectName("qtSceneTools");
        tools->setIconSize(QSize(24, 24));
        auto* toolGroup = new QActionGroup(this);
        toolGroup->setExclusive(true);
        std::array<QAction*, 3> toolActions{};
        const char* toolNames[]{"Move", "Rotate", "Scale"};
        const char* toolHints[]{"Move tool (W)", "Rotate tool (E)", "Scale tool (R)"};
        for (int i = 0; i < 3; ++i) {
            auto* action = tools->addAction(
                sceneToolIcon(i, sceneToolIconColor_), QString::fromUtf8(toolNames[i]));
            toolActions[i] = action;
            sceneToolActions_[size_t(i)] = action;
            action->setCheckable(true);
            if (auto* button = qobject_cast<QToolButton*>(tools->widgetForAction(action))) {
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                button->setAccessibleName(QString::fromUtf8(toolHints[i]));
            }
            action->setToolTip(QString::fromUtf8(toolHints[i]));
            action->setStatusTip(QString::fromUtf8(toolHints[i]));
            action->setObjectName(QString::fromUtf8(toolNames[i]));
            toolGroup->addAction(action);
            connect(action, &QAction::triggered, this, [this, i] {
                scene_->setTool(static_cast<QtSceneView::Tool>(i));
            });
        }
        auto* toolSpace = new QComboBox;
        toolSpace->addItems({"World", "Local"});
        toolSpace->setToolTip(
            "Tool coordinate space (X in viewport). Switching cancels an active drag.");
        toolSpace->setAccessibleName("Tool coordinate space");
        tools->addWidget(toolSpace);
        connect(
            toolSpace, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
                scene_->setSpace(index == 1 ? QtSceneView::Space::Local
                                            : QtSceneView::Space::World);
            });
        scene_->spaceChanged = [toolSpace](QtSceneView::Space space) {
            const QSignalBlocker blocker(toolSpace);
            toolSpace->setCurrentIndex(space == QtSceneView::Space::Local ? 1 : 0);
        };
        toolActions[0]->setChecked(true);
        scene_->toolChanged = [toolActions](QtSceneView::Tool tool) {
            toolActions[std::size_t(tool)]->setChecked(true);
        };
        scene_->selectionChanged = [this](Entity e, const std::vector<Entity>& batch) {
            if (e != selected_ && !components_->confirmPending()) {
                scene_->setSelection(selected_, selection_);
                return;
            }
            selected_ = e;
            selection_ = batch;
            rebuildHierarchy();
        };
        scene_->manipulationStarted = [this] { history_->commit(world_, selected_); };
        scene_->manipulationPreview = [this] {
            dirty_ = documentDirty();
            updateTitle();
            refreshInspector(false);
        };
        scene_->manipulationFinished = [this](bool apply) {
            if (apply) {
                edited();
            } else {
                dirty_ = documentDirty();
                updateTitle();
            }
            // Full refresh: light handle drags edit component values (range,
            // cone angle), which the component form must reload. Other pending
            // drafts are preserved by QtComponentStack::select().
            refreshInspector();
        };

        auto* focus = tools->addAction("Focus selected");
        focus->setShortcut(QKeySequence(Qt::Key_F));
        focus->setToolTip("Frame the selected objects in the Level view (F).");
        connect(focus, &QAction::triggered, this, [this] { scene_->focusSelection(); });
        auto* deleteSelected = tools->addAction("Delete selected", this, [this] {
            deleteHierarchySelection();
        });
        // Delete removes the selection while the Scene or Hierarchy has focus,
        // as in the legacy editor; text fields keep the key for editing.
        deleteSelected->setShortcut(QKeySequence::Delete);
        deleteSelected->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        deleteSelected->setToolTip("Remove the selected objects from the level (Delete).");
        scene_->addAction(deleteSelected);
        hierarchy_->addAction(deleteSelected);
        // Transport controls centred in the toolbar, as in the reference layout:
        // the same actions as in the Game menu, so both stay in step.
        const auto stretch = [] {
            auto* filler = new QWidget;
            filler->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            return filler;
        };
        tools->addWidget(stretch());
        playAction_->setIcon(transportIcon(0));
        pauseAction_->setIcon(transportIcon(1));
        stopAction_->setIcon(transportIcon(2));
        // The buttons show icons only; the tooltips also describe them to
        // screen readers.
        playAction_->setToolTip("Start the game (F5).");
        pauseAction_->setToolTip("Pause or resume the game (F6).");
        stopAction_->setToolTip("Stop the game (F7).");
        for (auto* action : {playAction_, pauseAction_, stopAction_}) {
            tools->addAction(action);
        }
        tools->addWidget(stretch());
        // Layout: the panels of the window and the default arrangement.
        auto* layoutButton = new QToolButton;
        layoutButton->setObjectName("qtLayoutButton");
        layoutButton->setText("Layout");
        layoutButton->setToolTip("Show or hide panels, or return to the default arrangement.");
        layoutButton->setPopupMode(QToolButton::InstantPopup);
        auto* layoutMenu = new QMenu(layoutButton);
        layoutMenu->addAction("Reset layout", this, [this] { resetLayout(); });
        layoutMenu->addSeparator();
        for (auto* panel : findChildren<QDockWidget*>()) {
            layoutMenu->addAction(panel->toggleViewAction());
        }
        layoutButton->setMenu(layoutMenu);
        tools->addWidget(layoutButton);
        auto hierarchyChanged = [this] {
            if (refreshing_ || selectionUpdateQueued_) {
                return;
            }
            selectionUpdateQueued_ = true;
            QTimer::singleShot(0, this, [this] {
                selectionUpdateQueued_ = false;
                if (refreshing_) {
                    return;
                }
                auto entity = [](QTreeWidgetItem* item) {
                    return item ? Entity{std::uint16_t(item->data(0, Qt::UserRole).toUInt()),
                                         std::uint16_t(item->data(0, Qt::UserRole + 1).toUInt())}
                                : Entity{};
                };
                std::vector<Entity> batch;
                for (auto* item : hierarchy_->selectedItems()) {
                    batch.push_back(entity(item));
                }
                auto primary = entity(hierarchy_->currentItem());
                if (std::find(batch.begin(), batch.end(), primary) == batch.end()) {
                    primary = batch.empty() ? Entity{} : batch.back();
                }
                if (primary != selected_ && !components_->confirmPending()) {
                    rebuildHierarchy();
                    return;
                }
                scene_->cancelManipulation();
                selected_ = primary;
                selection_ = std::move(batch);
                refreshInspector();
            });
        };
        connect(hierarchy_,
                &QTreeWidget::currentItemChanged,
                this,
                [hierarchyChanged](QTreeWidgetItem*, QTreeWidgetItem*) { hierarchyChanged(); });
        connect(hierarchy_, &QTreeWidget::itemSelectionChanged, this, hierarchyChanged);
        hierarchy_->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(hierarchy_,
                &QWidget::customContextMenuRequested,
                this,
                [this](const QPoint& position) { showHierarchyContextMenu(position); });
        connect(name_, &QLineEdit::editingFinished, this, [this] {
            if (refreshing_) {
                return;
            }
            if (auto* name = world_.tryGet<ObjectName>(selected_)) {
                name->value = name_->text().toStdString();
                edited();
                rebuildHierarchy();
            }
        });
        QSettings settings;
        const bool restored = restoreGeometry(settings.value("window/geometry").toByteArray());
        // The arrangement as built above is what "Reset layout" returns to.
        defaultLayout_ = saveState(layoutVersion);
        // A layout saved by an older build describes other panels: the default
        // arrangement is used instead until this one is saved.
        layoutRestored_ =
            restoreState(settings.value("window/layout").toByteArray(), layoutVersion);
        fitWindowToScreen(restored);
        createPrimitive(2, "Cube");
        history_ = std::make_unique<EditorHistory>(world_, selected_);
        savedSignature_ = projectContentState(world_, source_, scene_->camera());
        dirty_ = false;
        updateTitle();
        applyPreferences();
        autosaveClock_.start();
        auto* documentTimer = new QTimer(this);
        documentTimer->setInterval(1000);
        connect(documentTimer, &QTimer::timeout, this, [this] {
            try {
                if (scene_->manipulating() || QApplication::activeModalWidget()) {
                    return;
                }
                const bool dirty = documentDirty();
                if (dirty != dirty_) {
                    dirty_ = dirty;
                    updateTitle();
                }
                if (preferences_.autosaveSeconds > 0 && dirty_ && !file_.empty() &&
                    !components_->hasPendingDraft() &&
                    autosaveClock_.elapsed() >= qint64(preferences_.autosaveSeconds) * 1000) {
                    autosaveClock_.restart();
                    saveScene(false, true);
                }
            } catch (const std::exception& error) {
                log("Document tracking: " + QString::fromUtf8(error.what()));
            }
        });
        documentTimer->start();
        log("Experimental Qt editor: production renderer in Qt's context; native level "
            "open/save, undo/redo, component authoring, Inspector previews, asset "
            "management, terrain authoring, Play mode, Luau script editing, Animator "
            "controllers and game export. Lightmapping, occlusion and navmesh baking, the "
            "profiler, the river editor and the animation timeline remain migration work.");
    }
    void showProjectLauncher() {
        QDialog dialog(this);
        dialog.setWindowTitle("LegacyEngine — Projects");
        dialog.resize(600, 400);
        auto* layout = new QVBoxLayout(&dialog);
        auto* title = new QLabel("Open a project or create a new one");
        layout->addWidget(title);
        auto* recent = new QListWidget;
        layout->addWidget(recent);
        for (const auto& path : QSettings().value("projects/recent").toStringList()) {
            auto* item = new QListWidgetItem(path, recent);
            if (!std::filesystem::is_regular_file(std::filesystem::u8path(path.toStdString()))) {
                item->setText(path + " (missing)");
                item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            }
            item->setData(Qt::UserRole, path);
        }
        auto* create = new QPushButton("New project...");
        auto* open = new QPushButton("Browse for project file...");
        auto* openRecent = new QPushButton("Open selected recent project");
        auto* repairRecent = new QPushButton("Repair selected recent project...");
        repairRecent->setToolTip(
            "Create a full backup, recover invalid project properties, then repair supported "
            ".level and .prefab assets.");
        auto* clear = new QPushButton("Clear recent list");
        auto* cancel = new QPushButton("Continue in editor");
        for (auto* button : {create, open, openRecent, repairRecent, clear, cancel}) {
            layout->addWidget(button);
        }
        connect(create, &QPushButton::clicked, &dialog, [&] {
            if (newProject()) {
                dialog.accept();
            }
        });
        connect(open, &QPushButton::clicked, &dialog, [&] {
            if (openProjectFile()) {
                dialog.accept();
            }
        });
        auto selected = [&] {
            const auto* item = recent->currentItem();
            if (item && (item->flags() & Qt::ItemIsEnabled) &&
                openScene(item->data(Qt::UserRole).toString())) {
                dialog.accept();
            }
        };
        auto updateRecentActions = [recent, openRecent, repairRecent] {
            const auto* item = recent->currentItem();
            const bool available = item && (item->flags() & Qt::ItemIsEnabled);
            openRecent->setEnabled(available);
            const auto path = available
                                  ? std::filesystem::u8path(
                                        item->data(Qt::UserRole).toString().toStdString())
                                  : std::filesystem::path{};
            repairRecent->setEnabled(available && AssetManager::extension(path) == ".legacy");
        };
        connect(recent,
                &QListWidget::currentItemChanged,
                &dialog,
                [updateRecentActions](QListWidgetItem*, QListWidgetItem*) {
                    updateRecentActions();
                });
        updateRecentActions();
        connect(openRecent, &QPushButton::clicked, &dialog, selected);
        connect(repairRecent, &QPushButton::clicked, &dialog, [&] {
            const auto* item = recent->currentItem();
            if (!item || !(item->flags() & Qt::ItemIsEnabled)) {
                return;
            }
            const auto path = item->data(Qt::UserRole).toString();
            if (repairRecentProject(path)) {
                auto* current = recent->currentItem();
                if (current) {
                    const auto exact = current->data(Qt::UserRole).toString();
                    current->setText(exact + " (repaired)");
                }
            }
        });
        connect(recent, &QListWidget::itemDoubleClicked, &dialog, [&](QListWidgetItem*) {
            selected();
        });
        connect(clear, &QPushButton::clicked, &dialog, [&] {
            QSettings().remove("projects/recent");
            recent->clear();
        });
        connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
        dialog.exec();
    }
    // Opens on most of the desktop. A saved position is kept only while the
    // window lies entirely on a screen: one saved on a larger or removed monitor
    // must not open partly off-screen or larger than the desktop.
    void fitWindowToScreen(bool restored) {
        const auto* screen = QGuiApplication::screenAt(frameGeometry().center());
        const auto* anyScreen = screen ? screen : QGuiApplication::primaryScreen();
        if (!anyScreen) {
            return;
        }
        const QRect available = anyScreen->availableGeometry();
        if (restored && screen && available.contains(frameGeometry())) {
            return;
        }
        setGeometry(
            QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, openingSize(), available));
    }
    // The size the window opens at: four fifths of the desktop's width and nine
    // tenths of its height, and never less than 1024x680.
    QSize openingSize() const {
        const auto* screen = QGuiApplication::primaryScreen();
        if (!screen) {
            return QSize(1024, 680);
        }
        const QRect available = screen->availableGeometry();
        return QSize(qBound(1024, available.width() * 4 / 5, available.width()),
                     qBound(680, available.height() * 9 / 10, available.height()));
    }
    // The arrangement of the window, checked by the smoke check at every window
    // size: Hierarchy above the Project panel on the left, the Scene/Game tabs
    // above it in the middle, the Project panel running under both up to the
    // Inspector, which keeps the whole height on the right.
    void checkLayout() {
        const auto rect = [this](QWidget* widget) {
            return QRect(widget->mapTo(this, QPoint(0, 0)), widget->size());
        };
        const auto hierarchy = rect(findChild<QDockWidget*>("qtHierarchy"));
        const auto project = rect(findChild<QDockWidget*>("qtProject"));
        const auto inspector = rect(findChild<QDockWidget*>("qtInspector"));
        const auto tabs = rect(center_);
        qInfo("QT_LAYOUT: window %dx%d, minimum %dx%d; Hierarchy %d,%d %dx%d; Project %d,%d %dx%d; "
              "Inspector %d,%d %dx%d; Level/Game %d,%d %dx%d; folder tree %dx%d, contents %dx%d",
              width(),
              height(),
              minimumWidth(),
              minimumHeight(),
              hierarchy.x(),
              hierarchy.y(),
              hierarchy.width(),
              hierarchy.height(),
              project.x(),
              project.y(),
              project.width(),
              project.height(),
              inspector.x(),
              inspector.y(),
              inspector.width(),
              inspector.height(),
              tabs.x(),
              tabs.y(),
              tabs.width(),
              tabs.height(),
              projectTree_->width(),
              projectTree_->height(),
              assets_->width(),
              assets_->height());
        const auto aboutEqual = [](int a, int b) { return std::abs(a - b) <= 6; };
        // A panel's tabs are drawn above its dock, so the dock starts lower
        // than the Scene/Game tabs and above the Project panel; a divider is
        // that tab row plus the splitter.
        const auto divided = [](int lower, int upper) {
            return lower >= upper + 6 && lower <= upper + 48;
        };
        auto* panel = findChild<QDockWidget*>("qtProject");
        const bool arranged =
            // The Project panel spans the full width of the window, under the
            // Hierarchy, the Scene/Game tabs and the Inspector.
            hierarchy.left() <= 2 && project.left() <= 2 && project.right() >= width() - 2 &&
            inspector.right() >= width() - 2 && divided(project.top(), hierarchy.bottom()) &&
            divided(project.top(), tabs.bottom()) && divided(project.top(), inspector.bottom()) &&
            // Hierarchy and the Inspector are columns beside the Scene/Game tabs.
            divided(hierarchy.top(), tabs.top()) && aboutEqual(hierarchy.top(), inspector.top()) &&
            hierarchy.right() < tabs.left() && inspector.left() > tabs.right() &&
            tabifiedDockWidgets(panel).contains(findChild<QDockWidget*>("qtConsole")) &&
            projectTree_->width() >= 120 && assets_->width() >= 200 && center_->count() == 2 &&
            center_->tabText(0) == "Level" && center_->tabText(1) == "Game";
        if (!arranged) {
            throw std::runtime_error("The window is not arranged as specified (see QT_LAYOUT)");
        }
    }
    // The window as an image, for the CI layout check. QWidget::grab() does not
    // include the OpenGL views, so the visible view's framebuffer is painted
    // over its rectangle.
    QImage captureWindow() {
        auto image = grab().toImage().convertToFormat(QImage::Format_RGB32);
        if (auto* view = center_->currentWidget() == gamePage_ ? gameView_ : scene_) {
            QPainter painter(&image);
            painter.drawImage(QRect(view->mapTo(this, QPoint(0, 0)), view->size()),
                              view->grabFramebuffer());
        }
        return image;
    }
    // Writes the window at thumbnail size as raw RGB bytes; the name carries
    // "widthxheight". The capture replaces the earlier one of the same name,
    // so that each name is one image whatever sizes the window went through.
    void saveLayoutShot(const QString& directory, const char* name) {
        const auto image = captureWindow()
                               .scaled(480, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                               .convertToFormat(QImage::Format_RGB888);
        const auto prefix = QString::fromLatin1(name) + '-';
        QDir folder(directory);
        const auto older = folder.entryList({prefix + "*.rgb"}, QDir::Files);
        for (const auto& capture : older) {
            folder.remove(capture);
        }
        QFile file(directory + '/' + prefix + QString::number(image.width()) + 'x' +
                   QString::number(image.height()) + ".rgb");
        if (file.open(QIODevice::WriteOnly)) {
            // QImage pads every scanline to a multiple of four bytes; the
            // file holds the pixels only.
            const auto* rows = image.constBits();
            for (int y = 0; y < image.height(); ++y) {
                file.write(reinterpret_cast<const char*>(rows + y * image.bytesPerLine()),
                           qsizetype(image.width()) * 3);
            }
        }
    }
    // Lists the controls a screen reader cannot name, for the accessibility
    // audit of the smoke check: controls that take input or focus and have no
    // accessible name, text, buddy label, title or tooltip. It only reports;
    // controls inside another control count with that one.
    void auditAccessibility() {
        QSet<QWidget*> labelled;
        for (auto* label : findChildren<QLabel*>()) {
            if (label->buddy() && !label->text().isEmpty()) {
                labelled.insert(label->buddy());
            }
        }
        // One control, which may hold parts of its own such as scroll bars. A
        // scroll area is a container: its contents are audited one by one.
        const auto control = [](QWidget* widget) {
            return qobject_cast<QAbstractButton*>(widget) ||
                   qobject_cast<QAbstractSpinBox*>(widget) ||
                   qobject_cast<QAbstractItemView*>(widget) || qobject_cast<QComboBox*>(widget) ||
                   qobject_cast<QLineEdit*>(widget) || qobject_cast<QAbstractSlider*>(widget) ||
                   qobject_cast<QTabBar*>(widget) || qobject_cast<QPlainTextEdit*>(widget) ||
                   qobject_cast<QTextEdit*>(widget);
        };
        // Panels and tool bars take focus too, but hold controls of their own.
        const auto takesInput = [&control](QWidget* widget) {
            return control(widget) || qobject_cast<QDockWidget*>(widget) ||
                   qobject_cast<QToolBar*>(widget) || widget->focusPolicy() != Qt::NoFocus;
        };
        int unnamed = 0;
        for (auto* widget : findChildren<QWidget*>()) {
            // A part of a control, such as a scroll bar or a combo box's
            // pop-up, is named with that control.
            bool part = false;
            for (auto* owner = widget->parentWidget(); owner && owner != this;
                 owner = owner->parentWidget()) {
                part |= control(owner);
            }
            part |= qobject_cast<QScrollBar*>(widget) != nullptr ||
                    (qobject_cast<QTabBar*>(widget) && widget->parentWidget() &&
                     qobject_cast<QTabWidget*>(widget->parentWidget()->parentWidget()));
            // Qt's own overflow buttons of the menu bar and of a tool bar.
            part |= widget->objectName().endsWith("_ext_button");
            if (part || !takesInput(widget) || !widget->accessibleName().isEmpty() ||
                !widget->accessibleDescription().isEmpty() || !widget->toolTip().isEmpty() ||
                labelled.contains(widget)) {
                continue;
            }
            if (const auto* button = qobject_cast<QAbstractButton*>(widget);
                button && !button->text().isEmpty()) {
                continue;
            }
            if (const auto* bar = qobject_cast<QTabBar*>(widget)) {
                bool named = true;
                for (int index = 0; named && index < bar->count(); ++index) {
                    named = !bar->tabText(index).isEmpty();
                }
                if (named) {
                    continue;
                }
            }
            if (const auto* box = qobject_cast<QGroupBox*>(widget);
                box && !box->title().isEmpty()) {
                continue;
            }
            if (const auto* titled = qobject_cast<QDockWidget*>(widget)) {
                if (!titled->windowTitle().isEmpty()) {
                    continue;
                }
            }
            if (const auto* bar = qobject_cast<QToolBar*>(widget);
                bar && !bar->windowTitle().isEmpty()) {
                continue;
            }
            // Where the control is: the panel, tab and group box around it,
            // nearest last.
            QStringList path;
            for (auto* owner = widget->parentWidget(); owner && owner != this;
                 owner = owner->parentWidget()) {
                QString name;
                if (const auto* dock = qobject_cast<QDockWidget*>(owner)) {
                    name = dock->windowTitle();
                } else if (const auto* tabs = qobject_cast<QTabWidget*>(owner)) {
                    for (int index = 0; index < tabs->count() && name.isEmpty(); ++index) {
                        if (tabs->widget(index)->isAncestorOf(widget)) {
                            name = tabs->tabText(index);
                        }
                    }
                } else if (const auto* box = qobject_cast<QGroupBox*>(owner)) {
                    name = box->title();
                } else {
                    name = owner->objectName();
                }
                if (name.isEmpty() || name.startsWith("qt_")) {
                    continue;
                }
                path.prepend(name);
                if (path.size() == 3) {
                    break;
                }
            }
            if (!widget->objectName().isEmpty() && !widget->objectName().startsWith("qt_")) {
                path.prepend(widget->objectName());
            }
            const auto where = path.join(" > ");
            ++unnamed;
            if (unnamed <= 60) {
                qInfo("QT_A11Y: %s %s%s",
                      widget->metaObject()->className(),
                      where.toUtf8().constData(),
                      widget->isVisible() ? "" : " (hidden)");
            }
        }
        qInfo("QT_A11Y: unnamed controls: %d", unnamed);
    }
    // Explicit opt-in CI smoke check. Runs the real window/event loop and engine
    // renderer; normal editor launches never execute this path.
    void startSmokeCheck() {
        struct State {
            QTemporaryDir directory;
            QElapsedTimer elapsed;
            int stage = 0;
            std::uint64_t frames = 0, contexts = 0;
            QWidget* host = nullptr;
            QString failure;
            QRect window;
        };
        auto state = std::make_shared<State>();
        state->elapsed.start();
        state->window = geometry();
        scene_->reportError = [state](const QString& error) { state->failure = error; };
        gameView_->reportError = [state](const QString& error) { state->failure = error; };
        auto* timer = new QTimer(this);
        timer->setInterval(100);
        connect(timer, &QTimer::timeout, this, [this, state, timer] {
            auto require = [](bool condition, const char* message) {
                if (!condition) {
                    throw std::runtime_error(message);
                }
            };
            try {
                require(state->failure.isEmpty(), state->failure.toUtf8().constData());
                require(state->elapsed.elapsed() < 60000, "Qt smoke check timed out");
                require(state->directory.isValid(), "Cannot create smoke-check directory");
                const auto visibleView = [this] {
                    return center_->currentWidget() == gamePage_ ? gameView_ : scene_;
                };
                // Every stage starts once the visible view has painted a new
                // frame, so the layout has settled after the previous stage.
                auto* view = visibleView();
                if (!view->rendererReady() || view->renderedFrames() <= state->frames) {
                    view->update();
                    return;
                }
                auto image = view->grabFramebuffer();
                require(!image.isNull(), "Qt framebuffer readback failed");
                if (view == scene_) { // The Game preview is allowed to be plain.
                    bool varied = false;
                    const auto first = image.pixel(0, 0);
                    for (int y = 0; y < image.height() && !varied; y += 7) {
                        for (int x = 0; x < image.width(); x += 7) {
                            varied |= image.pixel(x, y) != first;
                        }
                    }
                    require(varied, "Qt framebuffer is blank/uniform");
                }
                // The window at the start of every stage, as the last stage
                // left it, for the CI thumbnails.
                const auto shots = qEnvironmentVariable("LEGACY_QT_SCREENSHOT_DIR");
                if (!shots.isEmpty() && center_->window() == this) {
                    QDir().mkpath(shots);
                    saveLayoutShot(shots, view == gameView_ ? "game" : "scene");
                }
                // Stages 0-4 check the arrangement at the default window size,
                // at three other sizes, then back at the default.
                const QSize sizes[]{QSize(1280, 800), QSize(1100, 700), QSize(960, 600)};
                if (state->stage < 5) {
                    if (state->stage > 0) {
                        if (state->stage <= 3) {
                            const auto wanted = sizes[state->stage - 1];
                            require(size() == wanted,
                                    "The window cannot be resized to the requested size");
                        } else {
                            require(geometry() == state->window,
                                    "The window did not return to its default size");
                        }
                    }
                    checkLayout();
                }
                if (state->stage < 5) {
                    if (state->stage < 3) {
                        resize(sizes[state->stage]);
                    } else if (state->stage == 3) {
                        setGeometry(state->window);
                    }
                } else if (state->stage == 5) {
                    // Exercise hierarchy signals and native Inspector valueChanged.
                    require(hierarchy_->topLevelItemCount() > 0, "Hierarchy is empty");
                    hierarchy_->setCurrentItem(nullptr);
                    hierarchy_->setCurrentItem(hierarchy_->topLevelItem(0));
                    require(world_.alive(selected_), "Hierarchy selection did not reach World");
                    const float before = world_.get<Transform>(selected_).position.x;
                    transform_[0]->setValue(before + 2);
                    require(world_.get<Transform>(selected_).position.x == before + 2,
                            "Inspector transform was not applied");
                    require(dirty_, "Transform did not mark level dirty");
                    undoRedo(false);
                    require(world_.get<Transform>(selected_).position.x == before,
                            "Transform undo failed");
                    undoRedo(true);
                    require(world_.get<Transform>(selected_).position.x == before + 2,
                            "Transform redo failed");
                    name_->setText("Qt smoke cube");
                    QMetaObject::invokeMethod(name_, "editingFinished", Qt::DirectConnection);
                    file_ = std::filesystem::u8path(state->directory.path().toStdString()) /
                            "smoke.level";
                    saveScene(false);
                    require(!dirty_ && std::filesystem::is_regular_file(file_),
                            "Level save failed");
                    const auto count = world_.entities().size();
                    openScene(QString::fromStdString(file_.u8string()));
                    require(world_.entities().size() == count, "Save/load changed entity count");
                    bool restored = false;
                    world_.eachReadOnly<ObjectName>([&](Entity entity, const ObjectName& name) {
                        const auto* transform = world_.tryGet<Transform>(entity);
                        restored |= name.value == "Qt smoke cube" && transform &&
                                    transform->position.x == before + 2;
                    });
                    require(restored && !dirty_, "Save/load did not preserve edited object");
                    // The Project search hides the items that do not match.
                    const int items = files_->rowCount(assets_->rootIndex());
                    assetSearch_->setText(QString(16, u'z'));
                    bool filtered = true;
                    for (int row = 0; row < items; ++row) {
                        filtered &= assets_->isRowHidden(row);
                    }
                    assetSearch_->clear();
                    for (int row = 0; row < items; ++row) {
                        filtered &= !assets_->isRowHidden(row);
                    }
                    require(filtered, "The Project search did not filter the folder");
                    // Enter opens the current folder, as a double-click does.
                    QModelIndex folder;
                    for (int row = 0;
                         row < files_->rowCount(assets_->rootIndex()) && !folder.isValid();
                         ++row) {
                        const auto index = files_->index(row, 0, assets_->rootIndex());
                        folder = files_->isDir(index) ? index : QModelIndex();
                    }
                    if (folder.isValid()) {
                        // What Enter and a double-click call; a key cannot
                        // be sent to the window from within the process.
                        const auto before = assets_->rootIndex();
                        assets_->setCurrentIndex(folder);
                        openAssetItem(assets_->currentIndex());
                        require(assets_->rootIndex() == folder, "Opening the asset folder failed");
                        browseAsset(before);
                    }
                    qInfo(
                        "QT_SMOKE: rendering, hierarchy selection, transform, undo/redo and save/load passed");
                    center_->setCurrentWidget(gamePage_);
                } else if (state->stage == 6) {
                    // The Game tab previews the scene and explains itself while
                    // no game runs.
                    require(!gameHint_->isHidden() && !gameHint_->text().isEmpty(),
                            "The Game tab lost its edit-time message");
                    require(gameView_->contextInitializations() > 0,
                            "The Game tab did not create an OpenGL context");
                    qInfo("QT_SMOKE: window layout, three window sizes and the Game tab passed");
                    center_->setCurrentWidget(scene_);
                } else if (state->stage == 7) {
                    // Move the Inspector's divider, as the user can.
                    resizeDocks({findChild<QDockWidget*>("qtInspector")},
                                {width() * 35 / 100},
                                Qt::Horizontal);
                } else if (state->stage == 8) {
                    // The new layout that resizeDocks() asked for is pending
                    // as a request; apply it before measuring.
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
                    require(findChild<QDockWidget*>("qtInspector")->width() >= width() * 30 / 100,
                            "The divider beside the Inspector does not move");
                    // What the Reset layout commands do.
                    resetLayout();
                } else if (state->stage == 9) {
                    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
                    checkLayout();
                    const int inspector = findChild<QDockWidget*>("qtInspector")->width();
                    require(std::abs(inspector - width() * 24 / 100) <= 6,
                            "Reset layout did not return to the default sizes");
                    qInfo("QT_SMOKE: divider and Reset layout passed");
                } else if (state->stage == 10) {
                    // Reparent across top-level windows to force Qt context recreation.
                    state->contexts = scene_->contextInitializations();
                    state->host = new QWidget(this, Qt::Window);
                    auto* layout = new QVBoxLayout(state->host);
                    layout->addWidget(takeCentralWidget());
                    state->host->resize(640, 480);
                    state->host->show();
                } else if (state->stage == 11) {
                    require(scene_->contextInitializations() > state->contexts,
                            "Reparenting did not recreate the Qt OpenGL context");
                    state->contexts = scene_->contextInitializations();
                    state->host->layout()->removeWidget(center_);
                    center_->setParent(this);
                    setCentralWidget(center_);
                    delete state->host;
                    state->host = nullptr;
                    center_->show();
                } else {
                    require(scene_->contextInitializations() > state->contexts,
                            "Returning the tabs did not recreate the Qt context");
                    qInfo("QT_SMOKE: context recreation and framebuffer readback passed");
                    auditAccessibility();
                    qInfo("QT_SMOKE: PASS");
                    timer->stop();
                    dirty_ = false;
                    QApplication::exit(0);
                }
                ++state->stage;
                state->frames = visibleView()->renderedFrames();
            } catch (const std::exception& error) {
                qCritical("QT_SMOKE: FAIL: %s", error.what());
                timer->stop();
                dirty_ = false;
                QApplication::exit(1);
            }
        });
        timer->start();
    }
    ~QtEditor() override {
        refreshing_ = true; // Ignore focus/selection signals during widget teardown.
        // The detached Game window is a top-level child, not a dock: it holds a
        // GL view over world_ and must go before the World member.
        delete gameWindow_;
        gameWindow_ = nullptr;
        gameView_ = nullptr;
        scene_->manipulationStarted = {};
        scene_->manipulationPreview = {};
        scene_->manipulationFinished = {};
        scene_->selectionChanged = {};
        scene_->toolChanged = {};
        scene_->spaceChanged = {};
        scene_->cancelManipulation();
        delete takeCentralWidget();
        scene_ = nullptr;
        gameView_ = nullptr; // It was a page of the centre's tabs.
        // Child callbacks must stop before the World member is destroyed.
        for (auto* panel : findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
            delete panel;
        }
    }

  public:
    // The proportions of the default arrangement, as in the reference editor:
    // Hierarchy takes about a fifth of the width and the Inspector about a
    // quarter, the Project panel about a third of the height. The Scene view
    // takes the rest of the window.
    //
    // The sizes are preferences: Qt keeps the sizes a layout already used
    // unless they are given again. They are therefore applied when the window
    // is first shown, right before Qt lays it out: if the layout has run
    // before (at the small size a window has before it is placed on its
    // screen), every panel has been squeezed to its minimum and the later
    // growth goes to the Scene view alone.
    void applyDefaultSizes() {
        resizeDocks(
            {findChild<QDockWidget*>("qtHierarchy"), findChild<QDockWidget*>("qtInspector")},
            {width() * 19 / 100, width() * 24 / 100},
            Qt::Horizontal);
        resizeDocks({findChild<QDockWidget*>("qtProject")}, {height() * 36 / 100}, Qt::Vertical);
    }
    // Returns to the arrangement the window opened with, with the default
    // sizes for its present size: the panels are shown again and tabbed as
    // they were, whatever the user moved, resized or hid.
    void resetLayout() {
        restoreState(defaultLayout_, layoutVersion);
        applyDefaultSizes();
    }
    void setVisible(bool visible) override {
        if (visible && !shown_) {
            shown_ = true;
            // A restored layout is the user's and is left as it is.
            if (!layoutRestored_) {
                applyDefaultSizes();
            }
        }
        QMainWindow::setVisible(visible);
    }

  protected:
    void closeEvent(QCloseEvent* event) override {
        if (play_.active()) {
            stopPlay();
        }
        if (!exitPrefabMode(true) || !confirmDiscard()) {
            event->ignore();
            return;
        }
        QSettings settings;
        settings.setValue("window/geometry", saveGeometry());
        settings.setValue("window/layout", saveState(layoutVersion));
        event->accept();
    }
};
} // namespace
int main(int argc, char** argv) {
    // Offline conversion precedes QApplication: no display, GL context, project
    // launcher or editor window is created in the child process.
    if (argc >= 2 && std::strcmp(argv[1], "--convert-model") == 0) {
        if (argc != 4) {
            std::fprintf(stderr, "Usage: LegacyEngineQt --convert-model SOURCE OUTPUT.lemesh\n");
            return 2;
        }
        try {
            convertModelAsset(std::filesystem::u8path(argv[2]), std::filesystem::u8path(argv[3]));
            return 0;
        } catch (const std::exception& error) {
            std::fprintf(stderr, "Model conversion failed: %s\n", error.what());
            return 1;
        }
    }
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    const bool smokeCheck = app.arguments().contains("--smoke-check");
    if (smokeCheck) {
        QSettings::setPath(
            QSettings::NativeFormat, QSettings::UserScope, qEnvironmentVariable("XDG_CONFIG_HOME"));
    }
    QApplication::setOrganizationName("LegacyEngine");
    QApplication::setApplicationName("LegacyEngineQtPrototype");
    app.setStyleSheet(QtThemes::styleSheet(QtThemes::light()));
    try {
        QtEditor window;
        window.show();
        if (smokeCheck) {
            window.startSmokeCheck();
        } else {
            QTimer::singleShot(0, &window, [&window] { window.showProjectLauncher(); });
        }
        return app.exec();
    } catch (const std::exception& error) {
        QMessageBox::critical(
            nullptr, "Qt prototype startup failed", QString::fromUtf8(error.what()));
        return 1;
    }
}
