#pragma once
#include "editor_qt/bone_attachment_tools.hpp"
#include "editor_qt/inspector_previews.hpp"
#include "editor_qt/material_dialog.hpp"
#include "editor_qt/model_parts_dialog.hpp"
#include "editor_qt/property_form.hpp"
#include "editor_qt/script_reference_dialog.hpp"
#include "project/project_io.hpp"
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <functional>
#include <type_traits>

// Native Qt component editing through the engine's validated wire codecs.
// Only a private single-entity World is decoded, never the open scene. Types
// with entity references use a separate generation-safe draft selector.
class QtComponentPanel final : public QWidget {
    struct Codec {
        const char* name;
        std::function<bool(const World&, Entity)> has;
        std::function<Json(const World&, Entity, const ProjectIO::Meshes&)> document;
        std::function<void(World&, Entity, const World&)> assign;
        std::function<void(World&, Entity)> remove;
        std::function<Entity(const World&, Entity)> reference;
        std::function<void(World&, Entity, Entity)> setReference;
    };
    template <class T> static Codec codec(const char* name) {
        return {name,
                [](const World& world, Entity e) { return world.has<T>(e); },
                [](const World& world, Entity e, const ProjectIO::Meshes& meshes) {
                    World isolated;
                    auto target = isolated.create();
                    if (const auto* transform = world.tryGet<Transform>(e)) {
                        isolated.add(target, *transform);
                    } else {
                        isolated.add(target, Transform{});
                    }
                    const auto* value = world.tryGet<T>(e);
                    auto component = value ? *value : T{};
                    if constexpr (std::is_same_v<T, MeshRenderer>) {
                        if (!value) {
                            component.mesh = meshes[2];
                        }
                    }
                    // Never serialize a live-scene handle into the isolated
                    // world's entity-index namespace (including accidental self links).
                    if constexpr (std::is_same_v<T, Camera>) {
                        component.targetEntity = {};
                    }
                    if constexpr (std::is_same_v<T, TPSCamera>) {
                        component.target = {};
                    }
                    if constexpr (std::is_same_v<T, BoneAttachment>) {
                        component.source = {};
                    }
                    isolated.add(target, component);
                    return parseJson(ProjectIO::encode(isolated, "", OrbitCamera{}, meshes));
                },
                [](World& world, Entity e, const World& isolated) {
                    const auto entities = isolated.entities();
                    if (entities.size() != 1 || !isolated.has<T>(entities.front())) {
                        throw std::runtime_error("Invalid component document");
                    }
                    world.add(e, *isolated.tryGet<T>(entities.front()));
                },
                [](World& world, Entity e) { world.remove<T>(e); },
                [](const World& world, Entity e) -> Entity {
                    const auto* value = world.tryGet<T>(e);
                    if (!value) {
                        return {};
                    }
                    if constexpr (std::is_same_v<T, Camera>) {
                        return value->targetEntity;
                    }
                    if constexpr (std::is_same_v<T, TPSCamera>) {
                        return value->target;
                    }
                    if constexpr (std::is_same_v<T, BoneAttachment>) {
                        return value->source;
                    }
                    return {};
                },
                [](World& world, Entity e, Entity target) {
                    if constexpr (std::is_same_v<T, Camera>) {
                        world.get<T>(e).targetEntity = target;
                    }
                    if constexpr (std::is_same_v<T, TPSCamera>) {
                        world.get<T>(e).target = target;
                    }
                    if constexpr (std::is_same_v<T, BoneAttachment>) {
                        world.get<T>(e).source = target;
                    }
                }};
    }
    World& world_;
    Entity selected_{};
    std::function<ProjectIO::Meshes()> meshes_;
    std::vector<Codec> codecs_;
    QComboBox* types_;
    QComboBox* reference_;
    QPushButton* browseNodes_;
    QWidget* materialActions_;
    std::filesystem::path assetRoot_;
    QLabel* referenceLabel_;
    std::vector<Entity> referenceChoices_;
    Entity referenceDraft_{};
    Entity nodeSourceDraft_{};
    bool hasReference() const {
        const auto name = types_->currentText();
        return name == "Camera" || name == "TPSCamera" || name == "BoneAttachment";
    }
    void loadReference(const Codec& codec) {
        reference_->clear();
        referenceChoices_.clear();
        const bool enabled = hasReference();
        reference_->setVisible(enabled);
        browseNodes_->setVisible(types_->currentText() == "BoneAttachment");
        materialActions_->setVisible(types_->currentText() == "MeshRenderer");
        referenceLabel_->setVisible(enabled);
        referenceDraft_ = codec.reference(world_, selected_);
        nodeSourceDraft_ = referenceDraft_;
        if (!enabled) {
            return;
        }
        referenceLabel_->setText(types_->currentText() == "BoneAttachment" ? "Source object"
                                                                           : "Target object");
        reference_->addItem("None");
        referenceChoices_.push_back({});
        int current = 0;
        for (const auto entity : world_.entities()) {
            if (!world_.has<Transform>(entity) || world_.has<TerrainTreeMember>(entity)) {
                continue;
            }
            const auto* name = world_.tryGet<ObjectName>(entity);
            reference_->addItem(
                QString("%1 [%2:%3]")
                    .arg(name ? QString::fromStdString(name->value) : QString("Object"))
                    .arg(entity.index)
                    .arg(entity.generation));
            referenceChoices_.push_back(entity);
            if (entity == referenceDraft_) {
                current = reference_->count() - 1;
            }
        }
        if (referenceDraft_ != Entity{} && current == 0) {
            reference_->addItem("Missing/generated reference — select None or a valid object");
            referenceChoices_.push_back(referenceDraft_);
            current = reference_->count() - 1;
        }
        reference_->setCurrentIndex(current);
    }
    QPlainTextEdit* json_;
    QtPropertyForm* properties_;
    QTabWidget* tabs_;
    bool rawDirty_ = false, pending_ = false;
    int draftType_ = 0;
    QLabel* status_;
    QLabel* guidance_;
    bool changing_ = false;
    void loadDraft() {
        if (changing_ || !world_.alive(selected_)) {
            return;
        }
        try {
            const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
            QString guidance;
            const QString name = QString::fromUtf8(codec.name);
            if (name == "MeshRenderer") {
                guidance =
                    "Material assignment is project-relative. Instance override toggles select which materialValues channels replace the shared .mat values. Load copies the assigned material into this draft only; Clear restores inheritance. Shared-asset editing and descendant renderer assignments are available above; imported topology/conversion remains in asset tools.";
            } else if (name == "Collider") {
                guidance =
                    "Collider: size/center use object space. Shape selects Box, Sphere, Capsule, Cone or Mesh. Mesh colliders use an authored model; this does not generate colliders.";
            } else if (name.endsWith("Light")) {
                guidance =
                    "Lighting: color channels remain HDR-capable. Range controls influence distance, not source radius. Static mode alone does not bake lighting; baking tools are a separate migration part.";
            } else if (name == "RigidBody") {
                guidance =
                    "Physics: mass, drag and velocities are validated on Apply. Kinematic bodies are controlled by authored motion rather than dynamic simulation.";
            } else if (name == "Camera") {
                guidance =
                    "Camera: viewport is normalized X/Y/width/height, not RGBA. Target object is selected separately using generation-safe scene handles.";
            } else if (name == "AudioSource") {
                guidance =
                    "Audio: select a project-relative clip. Editing is draft-only; the explicit audition action previews the raw clip without running scene audio.";
            } else if (name == "Raycast") {
                guidance =
                    "Query: select line, line-of-sight fan or sphere overlap. Query layers use the project registry; the explicit preview action runs the query on a frozen scene snapshot.";
            } else {
                guidance =
                    "Component properties are draft-only until Apply. Specialized asset/terrain/animation editors are separate migration work; Advanced JSON remains available.";
            }
            guidance_->setText(guidance);
            auto document = codec.document(world_, selected_, meshes_());
            changing_ = true;
            loadReference(codec);
            auto component = document.at("objects").at(0).at("components").at(codec.name);
            json_->setPlainText(QString::fromStdString(component.dump(2)));
            properties_->setDocument(std::move(component), QString::fromUtf8(codec.name));
            rawDirty_ = false;
            pending_ = false;
            changing_ = false;
            status_->setText(codec.has(world_, selected_)
                                 ? "Attached — edit properties and Apply"
                                 : "Not attached — Apply adds this component");
        } catch (const std::exception& error) {
            changing_ = true;
            json_->clear();
            properties_->setDocument(Json::object(), {});
            pending_ = rawDirty_ = false;
            changing_ = false;
            status_->setText(QString::fromUtf8(error.what()));
        }
    }

  public:
    std::function<void()> onEdited;
    QtComponentPanel(World& world,
                     std::function<ProjectIO::Meshes()> meshes,
                     QWidget* parent = nullptr)
        : QWidget(parent), world_(world), meshes_(std::move(meshes)) {
        codecs_ = {codec<MeshRenderer>("MeshRenderer"),
                   codec<Skybox>("Skybox"),
                   codec<ObjectLayer>("ObjectLayer"),
                   codec<ObjectTag>("ObjectTag"),
                   codec<Raycast>("Raycast"),
                   codec<Animation>("Animation"),
                   codec<Animator>("Animator"),
                   codec<Camera>("Camera"),
                   codec<TPSCamera>("TPSCamera"),
                   codec<BoneAttachment>("BoneAttachment"),
                   codec<Collider>("Collider"),
                   codec<RigidBody>("RigidBody"),
                   codec<DirectionalLight>("DirectionalLight"),
                   codec<PointLight>("PointLight"),
                   codec<SpotLight>("SpotLight"),
                   codec<AudioSource>("AudioSource"),
                   codec<AudioListener>("AudioListener"),
                   codec<ObjectActivity>("ObjectActivity"),
                   codec<CharacterController>("CharacterController"),
                   codec<FPSCamera>("FPSCamera"),
                   codec<ParticleSystem>("ParticleSystem"),
                   codec<Laser>("Laser"),
                   codec<LightShafts>("LightShafts"),
                   codec<CameraEffects>("CameraEffects"),
                   codec<Fog>("Fog"),
                   codec<CloudSystem>("CloudSystem"),
                   codec<River>("River"),
                   codec<Water>("Water"),
                   codec<Vehicle>("Vehicle"),
                   codec<NavMeshAgent>("NavMeshAgent"),
                   codec<NavMeshObstacle>("NavMeshObstacle"),
                   codec<Recoil>("Recoil"),
                   codec<Timer>("Timer"),
                   codec<Wind>("Wind"),
                   codec<Decal>("Decal")};
        auto* layout = new QVBoxLayout(this);
        auto* help = new QLabel(
            "Validated component properties. Apply changes only this component. Unapplied drafts are protected when object/component selection changes.");
        help->setWordWrap(true);
        layout->addWidget(help);
        types_ = new QComboBox;
        types_->setAccessibleName("Component type");
        for (const auto& codec : codecs_) {
            types_->addItem(QString::fromUtf8(codec.name));
        }
        layout->addWidget(types_);
        auto* modelParts = new QPushButton("Edit model-part material assignments…");
        layout->addWidget(modelParts);
        connect(modelParts, &QPushButton::clicked, this, [this] {
            if (!world_.alive(selected_) || !confirmPending()) {
                return;
            }
            try {
                QtModelPartsDialog dialog(this, world_, selected_, assetRoot_);
                dialog.exec();
                if (dialog.applied()) {
                    if (onEdited) {
                        onEdited();
                    }
                    loadDraft();
                }
            } catch (const std::exception& error) {
                status_->setText("Cannot edit model parts: " + QString::fromUtf8(error.what()));
            }
        });
        auto* scriptReferences = new QPushButton("Edit Luau entity-reference fields…");
        scriptReferences->setToolTip(
            "Edits existing exported reference values only; source/declaration tools are a separate migration part.");
        layout->addWidget(scriptReferences);
        connect(scriptReferences, &QPushButton::clicked, this, [this] {
            if (!world_.alive(selected_) || !confirmPending()) {
                return;
            }
            try {
                if (editQtScriptReferences(this, world_, selected_)) {
                    if (onEdited) {
                        onEdited();
                    }
                    loadDraft();
                }
            } catch (const std::exception& error) {
                status_->setText("Cannot edit script references: " +
                                 QString::fromUtf8(error.what()));
            }
        });
        guidance_ = new QLabel;
        guidance_->setAccessibleName("Component guidance");
        guidance_->setWordWrap(true);
        guidance_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(guidance_);
        referenceLabel_ = new QLabel;
        reference_ = new QComboBox;
        reference_->setAccessibleName("Draft scene reference");
        reference_->setToolTip(
            "Draft-only scene reference. IDs include generations. Missing targets are cleared on Apply. Choose source bone/node explicitly to load skeleton metadata.");
        referenceLabel_->hide();
        reference_->hide();
        layout->addWidget(referenceLabel_);
        layout->addWidget(reference_);
        connect(
            reference_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
                if (changing_ || index < 0 || std::size_t(index) >= referenceChoices_.size()) {
                    return;
                }
                referenceDraft_ = referenceChoices_[std::size_t(index)];
                pending_ = true;
                status_->setText("Reference draft modified — Apply to commit.");
            });
        browseNodes_ = new QPushButton("Choose source bone/node…");
        browseNodes_->hide();
        layout->addWidget(browseNodes_);
        connect(browseNodes_, &QPushButton::clicked, this, [this] {
            try {
                if (rawDirty_ || tabs_->currentIndex() != 0) {
                    throw std::runtime_error(
                        "Switch to Properties with valid JSON before choosing a node");
                }
                const auto& skeleton = QtBoneAttachments::sourceSkeleton(
                    world_, selected_, referenceDraft_, assetRoot_);
                auto draft = properties_->draft();
                const int current = draft.at("settings").value("node", -1);
                QStringList choices;
                choices.append("None [-1]");
                for (std::size_t index = 0; index < skeleton.names.size() && index <= 4095;
                     ++index) {
                    choices.append(QString("%1 [%2]")
                                       .arg(QString::fromStdString(skeleton.names[index]))
                                       .arg(qulonglong(index)));
                }
                bool accepted = false;
                const auto chosen = QInputDialog::getItem(
                    this,
                    "Source skeleton nodes",
                    "Bone/node",
                    choices,
                    current >= 0 && current + 1 < choices.size() ? current + 1 : 0,
                    false,
                    &accepted);
                if (!accepted) {
                    return;
                }
                const int index = choices.indexOf(chosen) - 1;
                draft["settings"]["node"] = index;
                properties_->setDocument(std::move(draft), "BoneAttachment");
                changing_ = true;
                json_->setPlainText(QString::fromStdString(properties_->draft().dump(2)));
                changing_ = false;
                nodeSourceDraft_ = referenceDraft_;
                pending_ = true;
                rawDirty_ = false;
                status_->setText("Node draft modified — Apply to validate and commit.");
            } catch (const std::exception& error) {
                status_->setText("Cannot choose node: " + QString::fromUtf8(error.what()));
            }
        });
        materialActions_ = new QWidget;
        auto* materialLayout = new QHBoxLayout(materialActions_);
        materialLayout->setContentsMargins(0, 0, 0, 0);
        auto* loadInstance = new QPushButton("Load assigned .mat into instance draft");
        auto* clearInstance = new QPushButton("Clear instance overrides");
        materialLayout->addWidget(loadInstance);
        materialLayout->addWidget(clearInstance);
        auto* sharedMaterial = new QPushButton("Edit shared .mat…");
        auto* newMaterial = new QPushButton("Create .mat…");
        materialLayout->addWidget(sharedMaterial);
        materialLayout->addWidget(newMaterial);
        auto openMaterial = [this](bool create) {
            try {
                if (assetRoot_.empty()) {
                    throw std::runtime_error("Open a project first");
                }
                if (!confirmPending()) {
                    return;
                }
                std::string path;
                if (create) {
                    const auto chosen =
                        QFileDialog::getSaveFileName(this,
                                                     "Create material (new file only)",
                                                     QString::fromStdString(assetRoot_.u8string()),
                                                     "Materials (*.mat)",
                                                     nullptr,
                                                     QFileDialog::DontConfirmOverwrite);
                    if (chosen.isEmpty()) {
                        return;
                    }
                    const auto root = std::filesystem::weakly_canonical(assetRoot_);
                    const auto file = std::filesystem::weakly_canonical(
                        std::filesystem::u8path(chosen.toStdString()));
                    const auto relative = file.lexically_relative(root);
                    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                        throw std::runtime_error(
                            "Choose a new .mat inside this project's Assets folder");
                    }
                    path = relative.generic_string();
                } else {
                    path = properties_->draft().at("material").get<std::string>();
                }
                QtMaterialDialog dialog(this, assetRoot_, path, create);
                dialog.exec();
                // Shared file saves are intentionally not scene-history edits.
                // New files are not silently assigned to the selected object.
            } catch (const std::exception& error) {
                status_->setText("Cannot edit material: " + QString::fromUtf8(error.what()));
            }
        };
        connect(
            sharedMaterial, &QPushButton::clicked, this, [openMaterial] { openMaterial(false); });
        connect(newMaterial, &QPushButton::clicked, this, [openMaterial] { openMaterial(true); });
        materialActions_->hide();
        layout->addWidget(materialActions_);
        auto changeMaterialDraft = [this](bool load) {
            try {
                if (types_->currentText() != "MeshRenderer") {
                    return;
                }
                if (rawDirty_ || tabs_->currentIndex() != 0) {
                    throw std::runtime_error("Switch to Properties with valid JSON first");
                }
                auto draft = properties_->draft();
                if (load) {
                    if (assetRoot_.empty()) {
                        throw std::runtime_error("Open a project first");
                    }
                    const auto path = draft.at("material").get<std::string>();
                    AssetManager assets;
                    assets.root = assetRoot_;
                    const auto material = loadMaterial(assets, path);
                    draft["materialValues"] = materialJson(material);
                    draft["materialOverrides"] = 255;
                } else {
                    draft["materialOverrides"] = 0;
                }
                properties_->setDocument(std::move(draft), "MeshRenderer");
                changing_ = true;
                json_->setPlainText(QString::fromStdString(properties_->draft().dump(2)));
                changing_ = false;
                pending_ = true;
                rawDirty_ = false;
                status_->setText(
                    "Instance material draft modified — Apply to commit. Shared asset unchanged.");
            } catch (const std::exception& error) {
                status_->setText("Material draft unchanged: " + QString::fromUtf8(error.what()));
            }
        };
        connect(loadInstance, &QPushButton::clicked, this, [changeMaterialDraft] {
            changeMaterialDraft(true);
        });
        connect(clearInstance, &QPushButton::clicked, this, [changeMaterialDraft] {
            changeMaterialDraft(false);
        });
        auto* preview = new QPushButton("Preview physics/query or audition audio…");
        layout->addWidget(preview);
        connect(preview, &QPushButton::clicked, this, [this] {
            try {
                const auto name = types_->currentText();
                if (name != "Collider" && name != "RigidBody" && name != "Raycast" &&
                    name != "AudioSource") {
                    throw std::runtime_error(
                        "Choose Collider, RigidBody, Raycast or AudioSource first");
                }
                if (!world_.alive(selected_)) {
                    return;
                }
                if (rawDirty_ || tabs_->currentIndex() != 0) {
                    throw std::runtime_error("Switch to Properties with valid JSON first");
                }
                const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
                auto document = codec.document(world_, selected_, meshes_());
                document["objects"][0]["components"][codec.name] = properties_->draft();
                ProjectIO::Loaded checked;
                ProjectIO::decode(document.dump(), checked, meshes_());
                if (name == "AudioSource") {
                    const auto entities = checked.world.entities();
                    auditionQtClip(
                        this, assetRoot_, checked.world.get<AudioSource>(entities.front()).clip);
                } else {
                    auto isolated = world_.snapshot();
                    codec.assign(*isolated, selected_, checked.world);
                    previewQtPhysics(this, *isolated, selected_, assetRoot_);
                }
            } catch (const std::exception& error) {
                status_->setText("Preview unavailable: " + QString::fromUtf8(error.what()));
            }
        });
        tabs_ = new QTabWidget;
        tabs_->setAccessibleName("Component properties");
        properties_ = new QtPropertyForm;
        json_ = new QPlainTextEdit;
        json_->setAccessibleName("Component properties as JSON");
        tabs_->addTab(properties_, "Properties");
        tabs_->addTab(json_, "Advanced JSON");
        layout->addWidget(tabs_);
        status_ = new QLabel;
        status_->setWordWrap(true);
        layout->addWidget(status_);
        properties_->onError = [this](const QString& error) { status_->setText(error); };
        properties_->onDraftChanged = [this] {
            if (changing_) {
                return;
            }
            pending_ = true;
            changing_ = true;
            json_->setPlainText(QString::fromStdString(properties_->draft().dump(2)));
            changing_ = false;
            rawDirty_ = false;
            status_->setText("Draft modified — Apply validates and commits this component.");
        };
        connect(json_, &QPlainTextEdit::textChanged, this, [this] {
            if (!changing_) {
                rawDirty_ = true;
                pending_ = true;
            }
        });
        connect(tabs_, &QTabWidget::currentChanged, this, [this](int tab) {
            if (changing_ || tab != 0 || !rawDirty_) {
                return;
            }
            try {
                const auto bytes = json_->toPlainText().toUtf8();
                if (bytes.size() > 65536) {
                    throw std::runtime_error("Component settings exceed 64 KiB");
                }
                auto value = parseJson(std::string(bytes.constData(), std::size_t(bytes.size())));
                properties_->setDocument(std::move(value), types_->currentText());
                rawDirty_ = false;
            } catch (const std::exception& error) {
                status_->setText("Invalid JSON draft: " + QString::fromUtf8(error.what()));
                changing_ = true;
                tabs_->setCurrentIndex(1);
                changing_ = false;
            }
        });

        auto* buttons = new QHBoxLayout;
        layout->addLayout(buttons);
        auto* draftAction = new QComboBox;
        draftAction->setAccessibleName("Draft actions");
        draftAction->addItems({"Draft actions…",
                               "Reset component to defaults",
                               "RigidBody: zero authored velocities",
                               "Audio: 2D",
                               "Audio: 3D",
                               "Raycast: include all layers",
                               "Raycast: include no layers"});
        layout->addWidget(draftAction);
        connect(draftAction, qOverload<int>(&QComboBox::activated), this, [this, draftAction](int action) {
            draftAction->setCurrentIndex(0);
            if (action <= 0 || !world_.alive(selected_)) {
                return;
            }
            try {
                if (rawDirty_ || tabs_->currentIndex() != 0) {
                    throw std::runtime_error("Switch to Properties with valid JSON first");
                }
                const auto component = types_->currentText();
                auto draft = properties_->draft();
                if (action == 1) {
                    if (QMessageBox::question(
                            this,
                            "Reset component draft",
                            "Replace this component draft with defaults? Nothing changes in the scene until Apply.",
                            QMessageBox::Yes | QMessageBox::Cancel,
                            QMessageBox::Cancel) != QMessageBox::Yes) {
                        return;
                    }
                    World defaults;
                    const auto entity = defaults.create();
                    const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
                    draft = codec.document(defaults, entity, meshes_())
                                .at("objects")
                                .at(0)
                                .at("components")
                                .at(codec.name);
                    referenceDraft_ = {};
                    nodeSourceDraft_ = {};
                    changing_ = true;
                    reference_->setCurrentIndex(0);
                    changing_ = false;
                } else if (action == 2 && component == "RigidBody") {
                    draft["linearVelocity"] = Json::array({0, 0, 0});
                    draft["angularVelocity"] = Json::array({0, 0, 0});
                } else if ((action == 3 || action == 4) && component == "AudioSource") {
                    draft["spatialBlend"] = action == 3 ? 0 : 1;
                } else if ((action == 5 || action == 6) && component == "Raycast") {
                    draft["layerMask"] = action == 5 ? std::uint32_t(~0u) : std::uint32_t(0);
                } else {
                    throw std::runtime_error(
                        "Choose the matching component before using this draft action");
                }
                properties_->setDocument(std::move(draft), component);
                changing_ = true;
                json_->setPlainText(QString::fromStdString(properties_->draft().dump(2)));
                changing_ = false;
                pending_ = true;
                rawDirty_ = false;
                status_->setText(
                    "Draft action ready — Apply validates and commits. No simulation or playback was started.");
            } catch (const std::exception& error) {
                status_->setText("Draft action not applied: " + QString::fromUtf8(error.what()));
            }
        });
        auto* apply = new QPushButton("Apply / Add");
        auto* remove = new QPushButton("Remove");
        auto* reload = new QPushButton("Reload properties");
        reload->setToolTip(
            "Refresh values and project layer/tag names; asks before discarding a draft.");
        buttons->addWidget(reload);
        connect(reload, &QPushButton::clicked, this, [this] {
            if (confirmPending()) {
                loadDraft();
            }
        });
        buttons->addWidget(apply);
        buttons->addWidget(remove);
        connect(types_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            if (changing_) {
                return;
            }
            if (!confirmPending()) {
                changing_ = true;
                types_->setCurrentIndex(draftType_);
                changing_ = false;
                return;
            }
            draftType_ = index;
            loadDraft();
        });
        connect(apply, &QPushButton::clicked, this, [this] {
            if (!world_.alive(selected_)) {
                return;
            }
            try {
                const auto text = json_->toPlainText().toUtf8();
                if (text.size() > 65536) {
                    throw std::runtime_error("Component settings exceed 64 KiB");
                }
                const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
                auto document = codec.document(world_, selected_, meshes_());
                document["objects"][0]["components"][codec.name] =
                    tabs_->currentIndex() == 0
                        ? properties_->draft()
                        : parseJson(std::string(text.constData(), std::size_t(text.size())));
                // Wire indices belong only to the decoder's isolated World.
                // Ignore raw indices; the scene selector is authoritative.
                auto& wire = document["objects"][0]["components"][codec.name];
                if (types_->currentText() == "Camera") {
                    wire["targetEntity"] = -1;
                }
                if (types_->currentText() == "TPSCamera") {
                    wire["target"] = -1;
                }
                if (types_->currentText() == "BoneAttachment") {
                    wire["source"] = -1;
                }
                ProjectIO::Loaded checked;
                ProjectIO::decode(document.dump(), checked, meshes_());
                auto target = referenceDraft_;
                if (!world_.alive(target) || !world_.has<Transform>(target) ||
                    world_.has<TerrainTreeMember>(target)) {
                    target = {};
                }
                if (types_->currentText() == "Camera") {
                    const auto entities = checked.world.entities();
                    if (checked.world.get<Camera>(entities.front()).active) {
                        bool anotherActive = false;
                        world_.each<Camera>([&](Entity entity, const Camera& camera) {
                            if (entity != selected_ && camera.active) {
                                anotherActive = true;
                            }
                        });
                        if (anotherActive) {
                            throw std::runtime_error(
                                "Another camera is active. Disable it before activating this one.");
                        }
                    }
                }
                if (types_->currentText() == "BoneAttachment") {
                    const auto entities = checked.world.entities();
                    auto draft = checked.world.get<BoneAttachment>(entities.front());
                    draft.source = target;
                    if (draft.enabled && target != Entity{} && target != nodeSourceDraft_) {
                        throw std::runtime_error(
                            "Source changed. Choose source bone/node again before applying.");
                    }
                    QtBoneAttachments::validate(world_, selected_, draft, assetRoot_);
                }
                codec.assign(world_, selected_, checked.world);
                if (hasReference()) {
                    codec.setReference(world_, selected_, target);
                }
                pending_ = false;
                if (onEdited) {
                    onEdited();
                }
                loadDraft();
            } catch (const std::exception& error) {
                status_->setText("Not applied: " + QString::fromUtf8(error.what()));
            }
        });
        connect(remove, &QPushButton::clicked, this, [this] {
            if (!world_.alive(selected_)) {
                return;
            }
            if (!confirmPending()) {
                return;
            }
            codecs_.at(std::size_t(types_->currentIndex())).remove(world_, selected_);
            if (onEdited) {
                onEdited();
            }
            loadDraft();
        });
        setEnabled(false);
    }
    void setAssetRoot(const std::filesystem::path& root) {
        assetRoot_ = root;
        properties_->setAssetRoot(root);
    }
    bool hasPendingDraft() const {
        return pending_;
    }
    Entity selection() const {
        return selected_;
    }
    bool confirmPending() {
        if (!pending_) {
            return true;
        }
        if (QMessageBox::question(
                this,
                "Unapplied component draft",
                "This component has unapplied edits. Cancel and use Apply to keep them, or discard the draft?",
                QMessageBox::Discard | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Discard) {
            return false;
        }
        pending_ = false;
        loadDraft();
        return true;
    }
    bool select(Entity e) {
        if (e == selected_ && pending_) {
            return true;
        }
        if (e != selected_ && !confirmPending()) {
            return false;
        }
        selected_ = e;
        setEnabled(world_.alive(e));
        if (world_.alive(e)) {
            loadDraft();
        } else {
            changing_ = true;
            json_->clear();
            properties_->setDocument(Json::object(), {});
            rawDirty_ = false;
            changing_ = false;
            pending_ = false;
        }
        return true;
    }
};
