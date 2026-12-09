// Experimental Qt editor migration: explicit native document operations.
#include "editor/editor_history.hpp"
#include "editor_qt/component_panel.hpp"
#include "editor_qt/levels_panel.hpp"
#include "editor_qt/scene_view.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "prefabs/prefab.hpp"
#include "project/project_io.hpp"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDebug>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QFormLayout>
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QQuaternion>
#include <QSettings>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVector3D>
#include <exception>

namespace {
class QtEditor final : public QMainWindow {
    World world_;
    Entity selected_{};
    std::unique_ptr<EditorHistory> history_;
    std::filesystem::path file_, assetRoot_;
    std::string source_, savedSignature_;
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    QtSceneView* scene_ = nullptr;
    QTreeWidget* hierarchy_ = nullptr;
    QLineEdit* name_ = nullptr;
    QWidget* inspector_ = nullptr;
    QtComponentPanel* components_ = nullptr;
    QtLevelsPanel* levels_ = nullptr;
    QPlainTextEdit* console_ = nullptr;
    QFileSystemModel* files_ = nullptr;
    QTreeView* assets_ = nullptr;
    std::array<QDoubleSpinBox*, 9> transform_{};
    bool refreshing_ = false, dirty_ = false;
    QByteArray defaultLayout_;
    QDockWidget*
    dock(const QString& title, const QString& id, QWidget* child, Qt::DockWidgetArea area) {
        auto* panel = new QDockWidget(title, this);
        panel->setObjectName(id);
        panel->setWidget(child);
        addDockWidget(area, panel);
        return panel;
    }
    void log(const QString& text) {
        console_->appendPlainText(text);
        statusBar()->showMessage(text, 6000);
    }
    void edited() {
        if (history_) {
            history_->commit(world_, selected_);
        }
        dirty_ = sceneSignature(world_) != savedSignature_;
        updateTitle();
        scene_->update();
    }
    void updateTitle() {
        setWindowTitle(
            QString::fromStdString(file_.empty() ? "Untitled" : file_.filename().u8string()) +
            (dirty_ ? " *" : "") + " — LegacyEngine Qt (experimental)");
        if (undo_) {
            undo_->setEnabled(history_ && history_->canUndo());
        }
        if (redo_) {
            redo_->setEnabled(history_ && history_->canRedo());
        }
    }
    bool confirmDiscard() {
        return !dirty_ || QMessageBox::question(this,
                                                "Unsaved scene",
                                                "Discard unsaved scene changes?",
                                                QMessageBox::Discard | QMessageBox::Cancel,
                                                QMessageBox::Cancel) == QMessageBox::Discard;
    }
    void undoRedo(bool redo) {
        scene_->cancelManipulation();
        try {
            if (history_ &&
                (redo ? history_->redo(world_, selected_) : history_->undo(world_, selected_))) {
                dirty_ = sceneSignature(world_) != savedSignature_;
                updateTitle();
                rebuildHierarchy();
            } else if (history_ && !history_->error.empty()) {
                log(QString::fromStdString(history_->error));
            }
        } catch (const std::exception& e) {
            log(QString::fromUtf8(e.what()));
        }
    }
    void rebuildHierarchy() {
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
            if (e == selected_) {
                hierarchy_->setCurrentItem(found->second);
            }
        }
        hierarchy_->expandAll();
        refreshing_ = false;
        refreshInspector();
        scene_->update();
    }
    void duplicateSelection() {
        scene_->cancelManipulation();
        if (!world_.has<Transform>(selected_)) {
            return;
        }
        const auto source = selected_;
        const auto before = world_.entities();
        try {
            const auto copy = Prefabs::clone(world_, source, world_);
            const auto parent = getParent(world_, source);
            if (parent != Entity{}) {
                ::setParent(world_, copy, parent);
            }
            if (auto* name = world_.tryGet<ObjectName>(copy)) {
                name->value += " Copy";
            }
            world_.get<Transform>(copy).position =
                world_.get<Transform>(copy).position + Vec3{1, 0, 0};
            updateHierarchy(world_);
            selected_ = copy;
            edited();
            rebuildHierarchy();
        } catch (const std::exception& error) {
            for (auto e : world_.entities()) {
                if (std::find(before.begin(), before.end(), e) == before.end()) {
                    world_.destroy(e);
                }
            }
            selected_ = source;
            log(QString::fromUtf8(error.what()));
            rebuildHierarchy();
        }
    }
    void chooseParent() {
        scene_->cancelManipulation();
        if (!world_.has<Transform>(selected_)) {
            return;
        }
        QStringList labels{"(Scene root — detach)"};
        std::vector<Entity> parents{{}};
        for (auto e : world_.entities()) {
            if (!world_.has<TerrainTreeMember>(e) && canParent(world_, selected_, e)) {
                const auto* name = world_.tryGet<ObjectName>(e);
                labels.push_back((name ? QString::fromStdString(name->value) : QString("Object")) +
                                 QString(" [%1:%2]").arg(e.index).arg(e.generation));
                parents.push_back(e);
            }
        }
        bool accepted = false;
        const auto chosen = QInputDialog::getItem(this,
                                                  "Set parent",
                                                  "Parent (world transform is preserved)",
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
        if (::setParent(world_, selected_, parents[std::size_t(index)])) {
            edited();
            rebuildHierarchy();
        }
    }
    void openScene(QString requested = {}) {
        if (!confirmDiscard()) {
            return;
        }
        const auto path =
            requested.isEmpty()
                ? QFileDialog::getOpenFileName(
                      this, "Open native scene", {}, "LegacyEngine scenes (*.legacy *.level)")
                : requested;
        if (path.isEmpty()) {
            return;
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
            world_.adopt(std::move(staged));
            file_ = file;
            assetRoot_ = root.lexically_normal();
            if (levels_) {
                levels_->setRoot(assetRoot_);
            }
            source_ = std::move(source);
            selected_ = {};
            scene_->setAssetRoot(assetRoot_);
            scene_->setCamera(camera);
            assets_->setRootIndex(
                files_->setRootPath(QString::fromStdString(assetRoot_.u8string())));
            history_ = std::make_unique<EditorHistory>(world_);
            savedSignature_ = sceneSignature(world_);
            dirty_ = false;
            updateTitle();
            rebuildHierarchy();
            log("Opened " + path);
        } catch (const std::exception& e) {
            QMessageBox::warning(this, "Open scene failed", QString::fromUtf8(e.what()));
        }
    }
    void saveScene(bool saveAs) {
        auto path = file_;
        if (saveAs || path.empty()) {
            const auto chosen = QFileDialog::getSaveFileName(
                this,
                "Save native scene",
                QString::fromStdString(file_.u8string()),
                "LegacyEngine level (*.level);;LegacyEngine project (*.legacy)");
            if (chosen.isEmpty()) {
                return;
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
            writeJsonFile(path, parseJson(encoded));
            file_ = path;
            if (levels_ && !assetRoot_.empty()) {
                levels_->refreshLevels();
            }
            savedSignature_ = sceneSignature(world_);
            dirty_ = false;
            updateTitle();
            log("Saved " + QString::fromStdString(path.u8string()));
        } catch (const std::exception& e) {
            QMessageBox::warning(this, "Save scene failed", QString::fromUtf8(e.what()));
        }
    }
    void refreshInspector(bool reloadComponentDraft = true) {
        scene_->setSelection(selected_);
        refreshing_ = true;
        const auto* transform = world_.tryGet<Transform>(selected_);
        inspector_->setEnabled(transform != nullptr);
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
        if (components_ && reloadComponentDraft) {
            components_->setAssetRoot(assetRoot_);
            components_->select(selected_);
        }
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
        if (world_.entities().size() >= ProjectIO::maxObjects) {
            log("Scene object limit reached");
            return;
        }
        auto entity = world_.create();
        world_.add(entity, ObjectName{name.toStdString()});
        world_.add(entity, Transform{{0, .5f, 0}});
        world_.add(entity,
                   MeshRenderer{scene_->meshes().at(std::size_t(mesh)), {.58f, .76f, .91f}});
        selected_ = entity;
        edited();
        rebuildHierarchy();
    }
    void openAsset(const QModelIndex& index) {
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
            log("Open a scene first to establish its asset root.");
            return;
        }
        try {
            AssetManager assets;
            assets.root = assetRoot_;
            const auto path =
                file.lexically_relative(std::filesystem::absolute(assetRoot_)).generic_string();
            const auto resolved = assets.resolve(path);
            (void)resolved;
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
                            throw std::runtime_error("Scene object limit exceeded");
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
    void chooseAssets() {
        const auto folder = QFileDialog::getExistingDirectory(this, "Browse assets (read-only)");
        if (folder.isEmpty()) {
            return;
        }
        assets_->setRootIndex(files_->setRootPath(folder));
        log("Browsing read-only: " + folder);
    }

  public:
    QtEditor() {
        history_ = std::make_unique<EditorHistory>(world_);
        setWindowTitle("LegacyEngine Qt — experimental editor");
        resize(1280, 800);
        setDockOptions(AnimatedDocks | AllowNestedDocks | AllowTabbedDocks);
        scene_ = new QtSceneView(world_, this);
        setCentralWidget(scene_);
        hierarchy_ = new QTreeWidget;
        hierarchy_->setHeaderLabel("Scene objects");
        dock("Hierarchy", "qtHierarchy", hierarchy_, Qt::LeftDockWidgetArea);
        inspector_ = new QWidget;
        auto* form = new QFormLayout(inspector_);
        name_ = new QLineEdit;
        form->addRow("Name", name_);
        const char* groups[]{"Position", "Rotation (degrees)", "Scale"};
        for (int group = 0; group < 3; ++group) {
            form->addRow(new QLabel(QString::fromUtf8(groups[group])));
            for (int axis = 0; axis < 3; ++axis) {
                const int index = group * 3 + axis;
                auto* spin = new QDoubleSpinBox;
                transform_[index] = spin;
                spin->setRange(group == 1 ? -360 : -100000, group == 1 ? 360 : 100000);
                spin->setDecimals(3);
                spin->setSingleStep(group == 1 ? 1 : .1);
                spin->setKeyboardTracking(false);
                form->addRow(QString(QChar('X' + axis)), spin);
                connect(spin, &QDoubleSpinBox::editingFinished, this, [this] { applyTransform(); });
                connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] {
                    applyTransform();
                });
            }
        }
        dock("Inspector", "qtInspector", inspector_, Qt::RightDockWidgetArea);
        components_ = new QtComponentPanel(world_, [this] { return scene_->meshes(); });
        components_->onEdited = [this] {
            edited();
            refreshInspector();
        };
        auto* componentDock =
            dock("Components", "qtComponents", components_, Qt::RightDockWidgetArea);
        tabifyDockWidget(findChild<QDockWidget*>("qtInspector"), componentDock);
        findChild<QDockWidget*>("qtInspector")->raise();

        files_ = new QFileSystemModel(this);
        files_->setReadOnly(true);
        files_->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
        assets_ = new QTreeView;
        assets_->setModel(files_);
        assets_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        assets_->setDragEnabled(false);
        assets_->setAcceptDrops(false);
        assets_->setRootIndex(files_->setRootPath(QDir::currentPath()));
        assets_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        dock("Assets (read-only)", "qtAssets", assets_, Qt::BottomDockWidgetArea);
        connect(assets_, &QTreeView::doubleClicked, this, [this](const QModelIndex& index) {
            openAsset(index);
        });
        assets_->setToolTip(
            "Double-click scene: open; model/prefab: place; material: assign to selected mesh. Source files remain read-only.");

        console_ = new QPlainTextEdit;
        console_->setReadOnly(true);
        console_->setMaximumBlockCount(1000);
        auto* consoleDock = dock("Console", "qtConsole", console_, Qt::BottomDockWidgetArea);
        scene_->reportError = [this](const QString& message) { log("Viewport: " + message); };
        levels_ = new QtLevelsPanel([this] { return scene_->meshes(); });
        levels_->onOpen = [this](const QString& path) { openScene(path); };
        levels_->onMessage = [this](const QString& message) { log(message); };
        auto* levelsDock = dock("Levels", "qtLevels", levels_, Qt::LeftDockWidgetArea);
        tabifyDockWidget(findChild<QDockWidget*>("qtHierarchy"), levelsDock);
        findChild<QDockWidget*>("qtHierarchy")->raise();
        auto* file = menuBar()->addMenu("&File");
        auto* open = file->addAction("Open scene...", this, [this] { openScene(); });
        open->setShortcut(QKeySequence::Open);
        auto* save = file->addAction("Save scene", this, [this] { saveScene(false); });
        save->setShortcut(QKeySequence::Save);
        auto* saveAs = file->addAction("Save scene as...", this, [this] { saveScene(true); });
        saveAs->setShortcut(QKeySequence::SaveAs);
        auto* edit = menuBar()->addMenu("&Edit");
        undo_ = edit->addAction("Undo", this, [this] { undoRedo(false); });
        undo_->setShortcut(QKeySequence::Undo);
        redo_ = edit->addAction("Redo", this, [this] { undoRedo(true); });
        redo_->setShortcut(QKeySequence::Redo);
        auto* duplicate =
            edit->addAction("Duplicate selected subtree", this, [this] { duplicateSelection(); });
        duplicate->setShortcut(QKeySequence("Ctrl+D"));
        edit->addAction("Set parent / detach...", this, [this] { chooseParent(); });

        file->addAction("Choose asset folder (read-only)...", this, [this] { chooseAssets(); });
        file->addSeparator();
        file->addAction("Exit", this, [this] { close(); });
        auto* objects = menuBar()->addMenu("&Create");
        const char* names[]{"Plane", "Cube", "Sphere", "Capsule", "Cone"};
        for (int i = 0; i < 5; ++i) {
            const auto label = QString::fromUtf8(names[i]);
            objects->addAction(label, this, [this, i, label] { createPrimitive(i + 1, label); });
        }
        auto* view = menuBar()->addMenu("&View");
        for (auto* panel : findChildren<QDockWidget*>()) {
            view->addAction(panel->toggleViewAction());
        }
        view->addAction("Reset layout", this, [this] { restoreState(defaultLayout_, 1); });
        auto* tools = addToolBar("Scene tools");
        tools->setObjectName("qtSceneTools");
        auto* toolGroup = new QActionGroup(this);
        toolGroup->setExclusive(true);
        std::array<QAction*, 3> toolActions{};
        const char* toolNames[]{"Move (W)", "Rotate (E)", "Scale (R)"};
        for (int i = 0; i < 3; ++i) {
            auto* action = tools->addAction(QString::fromUtf8(toolNames[i]));
            toolActions[i] = action;
            action->setCheckable(true);
            toolGroup->addAction(action);
            connect(action, &QAction::triggered, this, [this, i] {
                scene_->setTool(static_cast<QtSceneView::Tool>(i));
            });
        }
        toolActions[0]->setChecked(true);
        scene_->toolChanged = [toolActions](QtSceneView::Tool tool) {
            toolActions[std::size_t(tool)]->setChecked(true);
        };
        scene_->selectionChanged = [this](Entity e) {
            selected_ = e;
            rebuildHierarchy();
        };
        scene_->manipulationStarted = [this] { history_->commit(world_, selected_); };
        scene_->manipulationPreview = [this] {
            dirty_ = sceneSignature(world_) != savedSignature_;
            updateTitle();
            refreshInspector(false);
        };
        scene_->manipulationFinished = [this](bool apply) {
            if (apply) {
                edited();
            } else {
                dirty_ = sceneSignature(world_) != savedSignature_;
                updateTitle();
            }
            refreshInspector(false);
        };

        auto* focus = tools->addAction("Focus selected");
        focus->setShortcut(QKeySequence(Qt::Key_F));
        connect(focus, &QAction::triggered, this, [this] { scene_->focusEntity(selected_); });
        tools->addAction("Delete selected", this, [this] {
            if (world_.alive(selected_)) {
                // Delete the selected subtree; authored children never become orphans.
                std::vector<Entity> pending{selected_};
                for (std::size_t i = 0; i < pending.size(); ++i) {
                    const auto parent = pending[i];
                    world_.eachReadOnly<Parent>([&](Entity e, const Parent& value) {
                        if (value.entity == parent &&
                            std::find(pending.begin(), pending.end(), e) == pending.end()) {
                            pending.push_back(e);
                        }
                    });
                }
                for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
                    world_.destroy(*it);
                }
                selected_ = {};
                edited();
                rebuildHierarchy();
            }
        });
        connect(hierarchy_,
                &QTreeWidget::currentItemChanged,
                this,
                [this](QTreeWidgetItem* item, QTreeWidgetItem*) {
                    if (refreshing_) {
                        return;
                    }
                    selected_ =
                        item ? Entity{std::uint16_t(item->data(0, Qt::UserRole).toUInt()),
                                      std::uint16_t(item->data(0, Qt::UserRole + 1).toUInt())}
                             : Entity{};
                    refreshInspector();
                });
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
        tabifyDockWidget(findChild<QDockWidget*>("qtAssets"), consoleDock);
        findChild<QDockWidget*>("qtAssets")->raise();
        defaultLayout_ = saveState(1);
        QSettings settings;
        restoreGeometry(settings.value("window/geometry").toByteArray());
        restoreState(settings.value("window/layout").toByteArray(), 1);
        createPrimitive(2, "Cube");
        history_ = std::make_unique<EditorHistory>(world_, selected_);
        savedSignature_ = sceneSignature(world_);
        dirty_ = false;
        updateTitle();
        log("Experimental Qt editor: production renderer in Qt's context; native scene open/save and undo/redo. Physics/Play, animation tools and specialized component editors are not migrated yet.");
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
        };
        auto state = std::make_shared<State>();
        state->elapsed.start();
        scene_->reportError = [state](const QString& error) { state->failure = error; };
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
                if (!scene_->rendererReady() || scene_->renderedFrames() <= state->frames) {
                    scene_->update();
                    return;
                }
                auto image = scene_->grabFramebuffer();
                require(!image.isNull(), "Qt framebuffer readback failed");
                bool varied = false;
                const auto first = image.pixel(0, 0);
                for (int y = 0; y < image.height() && !varied; y += 7) {
                    for (int x = 0; x < image.width(); x += 7) {
                        varied |= image.pixel(x, y) != first;
                    }
                }
                require(varied, "Qt framebuffer is blank/uniform");
                if (state->stage == 0) {
                    // Exercise hierarchy signals and native Inspector valueChanged.
                    require(hierarchy_->topLevelItemCount() > 0, "Hierarchy is empty");
                    hierarchy_->setCurrentItem(nullptr);
                    hierarchy_->setCurrentItem(hierarchy_->topLevelItem(0));
                    require(world_.alive(selected_), "Hierarchy selection did not reach World");
                    const float before = world_.get<Transform>(selected_).position.x;
                    transform_[0]->setValue(before + 2);
                    require(world_.get<Transform>(selected_).position.x == before + 2,
                            "Inspector transform was not applied");
                    require(dirty_, "Transform did not mark scene dirty");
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
                            "Scene save failed");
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
                    qInfo(
                        "QT_SMOKE: rendering, hierarchy selection, transform, undo/redo and save/load passed");
                    state->frames = scene_->renderedFrames();
                    state->contexts = scene_->contextInitializations();
                    // Reparent across top-level windows to force Qt context recreation.
                    state->host = new QWidget(this, Qt::Window);
                    auto* layout = new QVBoxLayout(state->host);
                    layout->addWidget(takeCentralWidget());
                    state->host->resize(640, 480);
                    state->host->show();
                    state->stage = 1;
                } else if (state->stage == 1) {
                    require(scene_->contextInitializations() > state->contexts,
                            "Reparenting did not recreate the Qt OpenGL context");
                    state->frames = scene_->renderedFrames();
                    state->contexts = scene_->contextInitializations();
                    state->host->layout()->removeWidget(scene_);
                    setCentralWidget(scene_);
                    delete state->host;
                    state->host = nullptr;
                    scene_->show();
                    state->stage = 2;
                } else {
                    require(scene_->contextInitializations() > state->contexts,
                            "Returning viewport did not recreate the Qt context");
                    qInfo("QT_SMOKE: context recreation and framebuffer readback passed");
                    qInfo("QT_SMOKE: PASS");
                    timer->stop();
                    dirty_ = false;
                    QApplication::exit(0);
                }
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
        scene_->manipulationStarted = {};
        scene_->manipulationPreview = {};
        scene_->manipulationFinished = {};
        scene_->selectionChanged = {};
        scene_->toolChanged = {};
        scene_->cancelManipulation();
        delete takeCentralWidget();
        scene_ = nullptr;
        // Child callbacks must stop before the World member is destroyed.
        for (auto* panel : findChildren<QDockWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
            delete panel;
        }
    }

  protected:
    void closeEvent(QCloseEvent* event) override {
        if (!confirmDiscard()) {
            event->ignore();
            return;
        }
        QSettings settings;
        settings.setValue("window/geometry", saveGeometry());
        settings.setValue("window/layout", saveState(1));
        event->accept();
    }
};
} // namespace
int main(int argc, char** argv) {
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
    app.setStyleSheet(
        "QMainWindow, QDockWidget { background: #e7edf4; } QToolBar, QMenuBar { background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #ffffff,stop:0.48 #e6eff9,stop:0.52 #d4e2f1,stop:1 #f0f6fc); } QDockWidget::title { padding: 5px; color: #18354f; background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #f7fcff,stop:1 #c4d9eb); } QTreeView, QLineEdit, QDoubleSpinBox, QPlainTextEdit { background: #ffffff; color: #172c40; selection-background-color: #b8d9f4; selection-color: #10283c; }");
    try {
        QtEditor window;
        window.show();
        if (smokeCheck) {
            window.startSmokeCheck();
        }
        return app.exec();
    } catch (const std::exception& error) {
        QMessageBox::critical(
            nullptr, "Qt prototype startup failed", QString::fromUtf8(error.what()));
        return 1;
    }
}
