#pragma once
#include "editor_qt/property_form.hpp"
#include "project/project_io.hpp"
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <functional>
#include <type_traits>

// Native Qt component editing through the engine's validated wire codecs.
// Only a private single-entity World is decoded, never the open scene. Types
// containing cross-entity references are intentionally excluded from this adapter.
class QtComponentPanel final : public QWidget {
    struct Codec {
        const char* name;
        std::function<bool(const World&, Entity)> has;
        std::function<Json(const World&, Entity, const ProjectIO::Meshes&)> document;
        std::function<void(World&, Entity, const World&)> assign;
        std::function<void(World&, Entity)> remove;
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
                [](World& world, Entity e) { world.remove<T>(e); }};
    }
    World& world_;
    Entity selected_{};
    std::function<ProjectIO::Meshes()> meshes_;
    std::vector<Codec> codecs_;
    QComboBox* types_;
    QPlainTextEdit* json_;
    QtPropertyForm* properties_;
    QTabWidget* tabs_;
    bool rawDirty_ = false;
    QLabel* status_;
    bool changing_ = false;
    void loadDraft() {
        if (changing_ || !world_.alive(selected_)) {
            return;
        }
        try {
            const auto& codec = codecs_.at(std::size_t(types_->currentIndex()));
            auto document = codec.document(world_, selected_, meshes_());
            changing_ = true;
            auto component = document.at("objects").at(0).at("components").at(codec.name);
            json_->setPlainText(QString::fromStdString(component.dump(2)));
            properties_->setDocument(std::move(component), QString::fromUtf8(codec.name));
            rawDirty_ = false;
            changing_ = false;
            status_->setText(codec.has(world_, selected_)
                                 ? "Attached — edit properties and Apply"
                                 : "Not attached — Apply adds this component");
        } catch (const std::exception& error) {
            changing_ = false;
            json_->clear();
            properties_->setDocument(Json::object(), {});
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
                   codec<Vehicle>("Vehicle"),
                   codec<NavMeshAgent>("NavMeshAgent"),
                   codec<NavMeshObstacle>("NavMeshObstacle"),
                   codec<Recoil>("Recoil"),
                   codec<Timer>("Timer"),
                   codec<Wind>("Wind"),
                   codec<Decal>("Decal")};
        auto* layout = new QVBoxLayout(this);
        auto* help = new QLabel(
            "Validated component properties. Apply changes only this component. Drafts are discarded when object/component selection changes.");
        help->setWordWrap(true);
        layout->addWidget(help);
        types_ = new QComboBox;
        for (const auto& codec : codecs_) {
            types_->addItem(QString::fromUtf8(codec.name));
        }
        layout->addWidget(types_);
        tabs_ = new QTabWidget;
        properties_ = new QtPropertyForm;
        json_ = new QPlainTextEdit;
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
            changing_ = true;
            json_->setPlainText(QString::fromStdString(properties_->draft().dump(2)));
            changing_ = false;
            rawDirty_ = false;
            status_->setText("Draft modified — Apply validates and commits this component.");
        };
        connect(json_, &QPlainTextEdit::textChanged, this, [this] {
            if (!changing_) {
                rawDirty_ = true;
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
        auto* apply = new QPushButton("Apply / Add");
        auto* remove = new QPushButton("Remove");
        buttons->addWidget(apply);
        buttons->addWidget(remove);
        connect(
            types_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { loadDraft(); });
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
                ProjectIO::Loaded checked;
                ProjectIO::decode(document.dump(), checked, meshes_());
                codec.assign(world_, selected_, checked.world);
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
            codecs_.at(std::size_t(types_->currentIndex())).remove(world_, selected_);
            if (onEdited) {
                onEdited();
            }
            loadDraft();
        });
        setEnabled(false);
    }
    void setAssetRoot(const std::filesystem::path& root) {
        properties_->setAssetRoot(root);
    }
    void select(Entity e) {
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
        }
    }
};
