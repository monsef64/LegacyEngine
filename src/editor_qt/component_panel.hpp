#pragma once
#include "editor_qt/bone_attachment_tools.hpp"
#include "editor_qt/inspector_previews.hpp"
#include "editor_qt/material_dialog.hpp"
#include "editor_qt/model_parts_dialog.hpp"
#include "editor_qt/property_form.hpp"
#include "editor_qt/script_reference_dialog.hpp"
#include "project/project_io.hpp"
#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStringList>
#include <QSizePolicy>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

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
    static const std::vector<Codec>& registeredCodecs() {
        static const std::vector<Codec> values = {
            codec<MeshRenderer>("MeshRenderer"),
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
        return values;
    }
    World& world_;
    Entity selected_{};
    int fixedType_ = -1;
    std::function<ProjectIO::Meshes()> meshes_;
    std::vector<Codec> codecs_;
    QLabel* help_ = nullptr;
    QComboBox* types_ = nullptr;
    QComboBox* reference_ = nullptr;
    QPushButton* browseNodes_ = nullptr;
    QPushButton* modelPartsButton_ = nullptr;
    QPushButton* scriptReferencesButton_ = nullptr;
    QPushButton* previewButton_ = nullptr;
    QPushButton* applyButton_ = nullptr;
    QPushButton* removeButton_ = nullptr;
    QWidget* materialActions_ = nullptr;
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
    QtPropertyForm* properties_;
    bool pending_ = false;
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
            const bool attached = codec.has(world_, selected_);
            if (fixedType_ >= 0) {
                applyButton_->setText(attached ? "Apply" : "Apply / Add");
            }
            removeButton_->setVisible(attached || fixedType_ >= 0);
            if (fixedType_ >= 0) {
                removeButton_->setText(attached ? "Remove" : "Cancel Add");
            }
            modelPartsButton_->setVisible(name == "MeshRenderer" && attached);
            scriptReferencesButton_->setVisible(fixedType_ < 0 &&
                                                world_.has<LuauScript>(selected_));
            previewButton_->setVisible(name == "Collider" || name == "RigidBody" ||
                                       name == "Raycast" || name == "AudioSource");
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
                    "Component properties are draft-only until Apply. Specialized asset, terrain, and animation tools are available from their dedicated editor panels.";
            }
            guidance_->setText(guidance);
            auto document = codec.document(world_, selected_, meshes_());
            changing_ = true;
            loadReference(codec);
            auto component = document.at("objects").at(0).at("components").at(codec.name);
            properties_->setDocument(std::move(component), QString::fromUtf8(codec.name));
            pending_ = false;
            changing_ = false;
            status_->setText(codec.has(world_, selected_)
                                 ? "Attached — edit properties and Apply"
                                 : "Not attached — Apply adds this component");
        } catch (const std::exception& error) {
            changing_ = true;
            properties_->setDocument(Json::object(), {});
            pending_ = false;
            changing_ = false;
            status_->setText(QString::fromUtf8(error.what()));
        }
    }

  public:
    static QStringList availableComponentNames() {
        QStringList result;
        for (const auto& codec : registeredCodecs()) {
            result.push_back(QString::fromUtf8(codec.name));
        }
        return result;
    }
    static bool componentAttached(const World& world, Entity entity, int index) {
        const auto& all = registeredCodecs();
        return index >= 0 && std::size_t(index) < all.size() &&
               all[std::size_t(index)].has(world, entity);
    }
    std::function<void()> onEdited;
    std::function<void()> onCancelAdd;
    QtComponentPanel(World& world,
                     std::function<ProjectIO::Meshes()> meshes,
                     int fixedType = -1,
                     QWidget* parent = nullptr)
        : QWidget(parent), world_(world), fixedType_(fixedType), meshes_(std::move(meshes)) {
        codecs_ = registeredCodecs();
        if (fixedType_ < -1 || fixedType_ >= int(codecs_.size())) {
            throw std::out_of_range("Unknown Inspector component type");
        }
        auto* layout = new QVBoxLayout(this);
        help_ = new QLabel(
            "Validated component properties. Apply changes only this component. Unapplied drafts are protected when object/component selection changes.");
        help_->setWordWrap(true);
        help_->setVisible(fixedType_ < 0);
        layout->addWidget(help_);
        types_ = new QComboBox;
        types_->setAccessibleName("Component type");
        for (const auto& codec : codecs_) {
            types_->addItem(QString::fromUtf8(codec.name));
        }
        if (fixedType_ >= 0) {
            types_->setCurrentIndex(fixedType_);
        }
        types_->setVisible(fixedType_ < 0);
        layout->addWidget(types_);
        modelPartsButton_ = new QPushButton("Edit model-part material assignments…");
        auto* modelParts = modelPartsButton_;
        modelPartsButton_->setVisible(fixedType_ < 0 || fixedType_ == 0);
        layout->addWidget(modelPartsButton_);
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
        scriptReferencesButton_ = new QPushButton("Edit Luau entity-reference fields…");
        auto* scriptReferences = scriptReferencesButton_;
        scriptReferencesButton_->setVisible(fixedType_ < 0);
        scriptReferencesButton_->setToolTip(
            "Edits existing exported reference values only; source/declaration tools are a separate migration part.");
        layout->addWidget(scriptReferencesButton_);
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
                nodeSourceDraft_ = referenceDraft_;
                pending_ = true;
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
                pending_ = true;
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
        previewButton_ = new QPushButton("Preview physics/query or audition audio…");
        auto* preview = previewButton_;
        previewButton_->setVisible(fixedType_ < 0);
        layout->addWidget(previewButton_);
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
        properties_ = new QtPropertyForm;
        layout->addWidget(properties_, 1);
        status_ = new QLabel;
        status_->setWordWrap(true);
        layout->addWidget(status_);
        properties_->onError = [this](const QString& error) { status_->setText(error); };
        properties_->onDraftChanged = [this] {
            if (changing_) {
                return;
            }
            pending_ = true;
            status_->setText("Draft modified — Apply validates and commits this component.");
        };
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
                pending_ = true;
                status_->setText(
                    "Draft action ready — Apply validates and commits. No simulation or playback was started.");
            } catch (const std::exception& error) {
                status_->setText("Draft action not applied: " + QString::fromUtf8(error.what()));
            }
        });
        applyButton_ = new QPushButton(fixedType_ < 0 ? "Apply / Add" : "Apply");
        removeButton_ = new QPushButton("Remove");
        removeButton_->hide();
        auto* apply = applyButton_;
        auto* remove = removeButton_;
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
                const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
                auto document = codec.document(world_, selected_, meshes_());
                document["objects"][0]["components"][codec.name] = properties_->draft();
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
            const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
            if (fixedType_ >= 0 && !codec.has(world_, selected_)) {
                if (confirmPending() && onCancelAdd) {
                    pending_ = false;
                    onCancelAdd();
                }
                return;
            }
            if (!confirmPending()) {
                return;
            }
            codec.remove(world_, selected_);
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
    void discardPending() {
        if (pending_) {
            pending_ = false;
            loadDraft();
        }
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
            properties_->setDocument(Json::object(), {});
            changing_ = false;
            pending_ = false;
        }
        return true;
    }
};

// All attached components live together in a Unity-style Inspector stack.
// Each foldout owns an independent validated draft; the Add Component menu
// creates an unattached section without hiding the other components.
class QtComponentStack final : public QWidget {
    struct Section {
        int type = -1;
        QToolButton* header = nullptr;
        QWidget* body = nullptr;
        QtComponentPanel* editor = nullptr;
        bool keepWhenMissing = false;
    };
    World& world_;
    std::function<ProjectIO::Meshes()> meshes_;
    std::filesystem::path assetRoot_;
    Entity selected_{};
    QVBoxLayout* layout_ = nullptr;
    QToolButton* addButton_ = nullptr;
    QMenu* addMenu_ = nullptr;
    QToolButton* scriptHeader_ = nullptr;
    QWidget* scriptBody_ = nullptr;
    QLabel* scriptStatus_ = nullptr;
    bool scriptExpanded_ = true;
    std::vector<std::unique_ptr<Section>> sections_;

    Section* findSection(int type) const {
        for (const auto& section : sections_) {
            if (section->type == type) {
                return section.get();
            }
        }
        return nullptr;
    }
    void removeSectionAt(std::size_t index) {
        if (index >= sections_.size()) {
            return;
        }
        auto& section = *sections_[index];
        layout_->removeWidget(section.header);
        layout_->removeWidget(section.body);
        section.header->deleteLater();
        section.body->deleteLater();
        sections_.erase(sections_.begin() + std::ptrdiff_t(index));
    }
    void insertBeforeAdd(QWidget* widget) {
        const int index = layout_->indexOf(addButton_);
        layout_->insertWidget(index < 0 ? layout_->count() : index, widget);
    }
    Section* createSection(int type, bool expanded, bool keepWhenMissing) {
        if (auto* existing = findSection(type)) {
            existing->keepWhenMissing = existing->keepWhenMissing || keepWhenMissing;
            existing->header->setChecked(expanded);
            return existing;
        }
        const auto names = QtComponentPanel::availableComponentNames();
        if (type < 0 || type >= int(names.size())) {
            return nullptr;
        }
        const auto name = names[type];
        auto section = std::make_unique<Section>();
        section->type = type;
        section->keepWhenMissing = keepWhenMissing;
        section->header = new QToolButton(this);
        section->header->setObjectName("qtComponentFoldout_" + name);
        section->header->setAccessibleName(name + " component foldout");
        section->header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        section->header->setText(name);
        section->header->setCheckable(true);
        section->header->setChecked(expanded);
        section->header->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        section->header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        section->body = new QWidget(this);
        section->body->setObjectName("qtComponentBody_" + name);
        section->body->setVisible(expanded);
        auto* bodyLayout = new QVBoxLayout(section->body);
        bodyLayout->setContentsMargins(6, 2, 6, 8);
        bodyLayout->setSpacing(4);
        section->editor = new QtComponentPanel(world_, meshes_, type, section->body);
        section->editor->setAssetRoot(assetRoot_);
        section->editor->onEdited = [this] {
            if (onEdited) {
                onEdited();
            }
        };
        section->editor->onCancelAdd = [this, type] { removeSection(type); };
        bodyLayout->addWidget(section->editor);
        auto* header = section->header;
        auto* body = section->body;
        connect(header, &QToolButton::toggled, this, [header, body](bool open) {
            header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            body->setVisible(open);
        });
        section->editor->select(selected_);
        insertBeforeAdd(section->header);
        insertBeforeAdd(section->body);
        auto* result = section.get();
        sections_.push_back(std::move(section));
        return result;
    }
    void removeSection(int type) {
        for (std::size_t index = 0; index < sections_.size(); ++index) {
            if (sections_[index]->type == type) {
                removeSectionAt(index);
                return;
            }
        }
    }
    void createScriptSection() {
        if (scriptHeader_) {
            return;
        }
        scriptHeader_ = new QToolButton(this);
        scriptHeader_->setObjectName("qtLuauScriptFoldout");
        scriptHeader_->setAccessibleName("LuauScript component foldout");
        scriptHeader_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        scriptHeader_->setText("LuauScript");
        scriptHeader_->setCheckable(true);
        scriptHeader_->setChecked(scriptExpanded_);
        scriptHeader_->setArrowType(scriptExpanded_ ? Qt::DownArrow : Qt::RightArrow);
        scriptHeader_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        scriptBody_ = new QWidget(this);
        scriptBody_->setObjectName("qtLuauScriptBody");
        scriptBody_->setVisible(scriptExpanded_);
        auto* bodyLayout = new QVBoxLayout(scriptBody_);
        bodyLayout->setContentsMargins(6, 2, 6, 8);
        scriptStatus_ = new QLabel(
            "Script attachments are managed by the script tools. Existing exported entity references can be edited here.");
        scriptStatus_->setWordWrap(true);
        bodyLayout->addWidget(scriptStatus_);
        auto* editReferences = new QPushButton("Edit Luau entity-reference fields…", scriptBody_);
        editReferences->setToolTip(
            "Edits existing exported reference values only; source and declaration tools are separate.");
        bodyLayout->addWidget(editReferences);
        connect(editReferences, &QPushButton::clicked, this, [this] {
            if (!world_.alive(selected_) || !confirmPending()) {
                return;
            }
            try {
                if (editQtScriptReferences(this, world_, selected_) && onEdited) {
                    onEdited();
                }
            } catch (const std::exception& error) {
                scriptStatus_->setText("Cannot edit script references: " +
                                       QString::fromUtf8(error.what()));
            }
        });
        auto* header = scriptHeader_;
        auto* body = scriptBody_;
        connect(header, &QToolButton::toggled, this, [this, header, body](bool open) {
            scriptExpanded_ = open;
            header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            body->setVisible(open);
        });
        insertBeforeAdd(scriptHeader_);
        insertBeforeAdd(scriptBody_);
    }
    void refreshAddMenu() {
        addMenu_->clear();
        if (!world_.alive(selected_)) {
            auto* action = addMenu_->addAction("Select an object first");
            action->setEnabled(false);
            return;
        }
        const auto names = QtComponentPanel::availableComponentNames();
        const int count = int(names.size());
        for (int type = 0; type < count; ++type) {
            if (QtComponentPanel::componentAttached(world_, selected_, type) ||
                findSection(type)) {
                continue;
            }
            auto* action = addMenu_->addAction(names[type]);
            connect(action, &QAction::triggered, this, [this, type] { addComponent(type); });
        }
        if (addMenu_->actions().isEmpty()) {
            auto* action = addMenu_->addAction(
                "Every component is attached or already has an Inspector section");
            action->setEnabled(false);
        }
    }
    void addComponent(int type) {
        if (!world_.alive(selected_)) {
            return;
        }
        auto* section = createSection(type, true, true);
        if (!section) {
            return;
        }
        section->header->setChecked(true);
        section->editor->setFocus(Qt::OtherFocusReason);
    }

  public:
    std::function<void()> onEdited;
    QtComponentStack(World& world,
                     std::function<ProjectIO::Meshes()> meshes,
                     QWidget* parent = nullptr)
        : QWidget(parent), world_(world), meshes_(std::move(meshes)) {
        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(0, 0, 0, 0);
        layout_->setSpacing(2);
        addButton_ = new QToolButton(this);
        addButton_->setObjectName("qtAddComponent");
        addButton_->setAccessibleName("Add Component");
        addButton_->setText("Add Component");
        addButton_->setToolTip("Add a component section to the selected object.");
        addButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        addButton_->setPopupMode(QToolButton::InstantPopup);
        addMenu_ = new QMenu(addButton_);
        addMenu_->setAccessibleName("Available components");
        addButton_->setMenu(addMenu_);
        layout_->addWidget(addButton_);
        layout_->addStretch(1);
        connect(addMenu_, &QMenu::aboutToShow, this, [this] { refreshAddMenu(); });
        setEnabled(false);
    }
    void setAssetRoot(const std::filesystem::path& root) {
        assetRoot_ = root;
        for (auto& section : sections_) {
            section->editor->setAssetRoot(root);
        }
    }
    bool hasPendingDraft() const {
        return std::any_of(sections_.begin(), sections_.end(), [](const auto& section) {
            return section->editor->hasPendingDraft();
        });
    }
    Entity selection() const {
        return selected_;
    }
    bool confirmPending() {
        if (!hasPendingDraft()) {
            return true;
        }
        if (QMessageBox::question(
                this,
                "Unapplied component drafts",
                "One or more component sections have unapplied edits. Cancel to return to the "
                "Inspector and apply them, or Discard to abandon all pending drafts?",
                QMessageBox::Discard | QMessageBox::Cancel,
                QMessageBox::Cancel) != QMessageBox::Discard) {
            return false;
        }
        for (std::size_t index = 0; index < sections_.size();) {
            auto& section = *sections_[index];
            if (!section.editor->hasPendingDraft()) {
                ++index;
                continue;
            }
            if (!QtComponentPanel::componentAttached(world_, selected_, section.type)) {
                removeSectionAt(index); // Discard an unapplied Add Component section entirely.
            } else {
                section.editor->discardPending();
                ++index;
            }
        }
        return true;
    }
    bool select(Entity entity) {
        if (entity != selected_ && !confirmPending()) {
            return false;
        }
        const bool changed = entity != selected_;
        selected_ = entity;
        setEnabled(world_.alive(entity));
        addButton_->setEnabled(world_.alive(entity));
        if (changed) {
            for (auto& section : sections_) {
                section->keepWhenMissing = false;
            }
        }
        for (auto& section : sections_) {
            if (!section->editor->select(entity)) {
                return false;
            }
        }
        if (world_.alive(entity)) {
            const auto names = QtComponentPanel::availableComponentNames();
            const int count = int(names.size());
            for (int type = 0; type < count; ++type) {
                if (QtComponentPanel::componentAttached(world_, entity, type) &&
                    !findSection(type)) {
                    createSection(type, true, false);
                }
            }
            for (std::size_t index = 0; index < sections_.size();) {
                auto& section = *sections_[index];
                const bool attached =
                    QtComponentPanel::componentAttached(world_, entity, section.type);
                if (attached) {
                    section.keepWhenMissing = false;
                }
                if (!attached && !section.keepWhenMissing &&
                    !section.editor->hasPendingDraft()) {
                    removeSectionAt(index);
                } else {
                    ++index;
                }
            }
            if (world_.has<LuauScript>(entity)) {
                createScriptSection();
            }
            if (scriptHeader_) {
                const bool hasScripts = world_.has<LuauScript>(entity);
                scriptHeader_->setVisible(hasScripts);
                scriptBody_->setVisible(hasScripts && scriptExpanded_);
            }
        } else {
            while (!sections_.empty()) {
                removeSectionAt(sections_.size() - 1);
            }
            if (scriptHeader_) {
                scriptHeader_->hide();
                scriptBody_->hide();
            }
        }
        return true;
    }
};
