#pragma once
#include "assets/asset_revision.hpp"
#include "core/worker_pool.hpp"
#include "editor/editor_history.hpp"
#include "lighting/lightmap_baker.hpp"
#include "lighting/lightmap_state.hpp"
#include "models/model_asset.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <filesystem>
#include <future>
#include <string>

// Native lightmapping bake. Objects and static lights are gathered exactly like
// the legacy Lighting window, the bake runs on the shared worker pool and the
// result is published only if the scene, project and asset revision are
// unchanged — otherwise the bake is discarded instead of applied to a moved
// scene.
class QtLightmappingDialog final : public QDialog {
  public:
    QtLightmappingDialog(QWidget* parent,
                         World& world,
                         AssetManager assets,
                         ProjectIO::Meshes meshes,
                         EditorHistory& history,
                         std::string levelName)
        : QDialog(parent), world_(world), assets_(std::move(assets)), meshes_(meshes),
          history_(history), level_(std::move(levelName)) {
        setWindowTitle(level_.empty() ? "Lighting"
                                      : "Lighting — " + QString::fromStdString(level_));
        resize(560, 420);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        quality_ = new QComboBox;
        quality_->addItems(
            {"Draft (8 texels/metre)", "Medium (16 texels/metre)", "High (32 texels/metre)"});
        quality_->setCurrentIndex(1);
        form->addRow("Lightmap quality", quality_);
        bias_ = new QDoubleSpinBox;
        bias_->setRange(.0001, .1);
        bias_->setDecimals(4);
        bias_->setSingleStep(.0005);
        bias_->setValue(settings_.bias);
        form->addRow("Shadow ray bias", bias_);
        samples_ = new QSpinBox;
        samples_->setRange(4, 128);
        samples_->setValue(settings_.samples);
        form->addRow("Soft shadow samples", samples_);
        layout->addLayout(form);
        auto* hint =
            new QLabel("Baked direct lighting only. Terrain atlases are 256, 512 or 1024 px "
                       "depending on quality; atlases use lossless PNG. Set light Source radius or "
                       "Sun angular softness to soften shadows.");
        hint->setWordWrap(true);
        hint->setTextFormat(Qt::PlainText);
        layout->addWidget(hint);
        counts_ = new QLabel;
        counts_->setTextFormat(Qt::PlainText);
        layout->addWidget(counts_);
        progress_ = new QProgressBar;
        progress_->setRange(0, 1);
        progress_->setValue(0);
        layout->addWidget(progress_);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QHBoxLayout;
        bake_ = new QPushButton("Bake level");
        cancel_ = new QPushButton("Cancel bake");
        close_ = new QPushButton("Close");
        buttons->addWidget(bake_);
        buttons->addWidget(cancel_);
        buttons->addStretch();
        buttons->addWidget(close_);
        layout->addLayout(buttons);
        cancel_->setEnabled(false);
        connect(close_, &QPushButton::clicked, this, &QDialog::reject);
        connect(bake_, &QPushButton::clicked, this, [this] { startBake(); });
        connect(cancel_, &QPushButton::clicked, this, [this] {
            if (bakeProgress_) {
                bakeProgress_->cancel = true;
            }
            status_->setText("Cancelling bake…");
        });
        connect(quality_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            settings_.tile = 8 << index;
        });
        connect(bias_, &QDoubleSpinBox::valueChanged, this, [this](double value) {
            settings_.bias = float(value);
        });
        connect(samples_, &QSpinBox::valueChanged, this, [this](int value) {
            settings_.samples = value;
        });
        timer_ = new QTimer(this);
        connect(timer_, &QTimer::timeout, this, [this] { pollBake(); });
        refreshCounts();
        status_->setText("Bake writes atlases next to the project and assigns them to the "
                         "static objects. Save the level to keep the assignments.");
    }
    ~QtLightmappingDialog() override {
        if (bakeProgress_) {
            bakeProgress_->cancel = true;
        }
    }

  private:
    World& world_;
    AssetManager assets_;
    ProjectIO::Meshes meshes_;
    EditorHistory& history_;
    std::string level_;
    Lightmapping::Settings settings_;
    Lightmapping::ValidationCache validation_;
    std::shared_ptr<Lightmapping::Progress> bakeProgress_;
    std::future<std::shared_ptr<Lightmapping::Result>> future_;
    std::string signature_, bakingState_, rootPath_;
    unsigned revision_ = 0;
    QComboBox* quality_ = nullptr;
    QDoubleSpinBox* bias_ = nullptr;
    QSpinBox* samples_ = nullptr;
    QLabel *counts_ = nullptr, *status_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton *bake_ = nullptr, *cancel_ = nullptr, *close_ = nullptr;
    QTimer* timer_ = nullptr;
    static bool eligible(World& world,
                         Entity e,
                         const Transform& t,
                         const MeshRenderer& r,
                         const ProjectIO::Meshes& meshes) {
        if (!t.isStatic || !isActive(world, e) || world.has<Animation>(e) ||
            world.has<CharacterController>(e) || world.has<Camera>(e)) {
            return false;
        }
        if (const auto* body = world.tryGet<RigidBody>(e); body && body->mass > 0) {
            return false;
        }
        if (std::abs(t.scale.x * t.scale.y * t.scale.z) < 1e-12f) {
            return false;
        }
        Entity parent = getParent(world, e);
        for (unsigned depth = 0; world.alive(parent); ++depth, parent = getParent(world, parent)) {
            if (depth >= 128 || world.has<Animation>(parent)) {
                return false;
            }
            if (const auto* body = world.tryGet<RigidBody>(parent); body && body->mass > 0) {
                return false;
            }
        }
        if (!r.model.empty()) {
            return true;
        }
        for (int i = 1; i < 6; ++i) {
            if (r.mesh.id == meshes[i].id) {
                return true;
            }
        }
        return false;
    }
    void gather(std::vector<Lightmapping::Object>& objects,
                std::vector<Lightmapping::Light>& lights) {
        const auto staticState = Lightmapping::staticState(world_, assets_);
        world_.eachReadOnly<Transform, MeshRenderer>(
            [&](Entity e, const Transform& t, const MeshRenderer& r) {
                if (world_.has<Terrain>(e)) {
                    return;
                }
                if (eligible(world_, e, t, r, meshes_)) {
                    objects.push_back({e, t, r, nullptr});
                }
            });
        world_.eachReadOnly<Transform, Terrain>(
            [&](Entity e, const Transform& t, const Terrain& terrain) {
                MeshRenderer eligibility;
                eligibility.mesh = meshes_[1];
                if (!terrain.data || !eligible(world_, e, t, eligibility, meshes_)) {
                    return;
                }
                MeshRenderer renderer;
                renderer.lightmap = terrain.data->lightmap;
                renderer.lightmapGrid = 1;
                objects.push_back({e, t, renderer, terrain.data});
            });
        auto collect = [&](int type, Entity e, const LightSettings& light, const Transform& t) {
            if (light.mode == 1 && isActive(world_, e) && light.enabled && light.intensity > 0 &&
                validLight(light)) {
                Lightmapping::Light entry{
                    light, t.position, rotateVector(normalize(t.rotation), {0, 0, -1}), type};
                entry.entity = e;
                entry.right = rotateVector(normalize(t.rotation), {1, 0, 0});
                entry.up = rotateVector(normalize(t.rotation), {0, 1, 0});
                lights.push_back(std::move(entry));
            }
        };
        world_.eachReadOnly<DirectionalLight, Transform>(
            [&](Entity e, const DirectionalLight& light, const Transform& t) {
                collect(0, e, light, t);
            });
        world_.eachReadOnly<PointLight, Transform>(
            [&](Entity e, const PointLight& light, const Transform& t) {
                collect(1, e, light, t);
            });
        world_.eachReadOnly<SpotLight, Transform>(
            [&](Entity e, const SpotLight& light, const Transform& t) { collect(2, e, light, t); });
        (void)staticState;
    }
    void refreshCounts() {
        std::vector<Lightmapping::Object> objects;
        std::vector<Lightmapping::Light> lights;
        gather(objects, lights);
        int baked = 0;
        const auto state = Lightmapping::staticState(world_, assets_);
        for (const auto& object : objects) {
            if (validation_.valid(assets_, object.renderer, state)) {
                ++baked;
            }
        }
        counts_->setText(QString("Eligible objects: %1   Already baked: %2   Static lights: %3")
                             .arg(objects.size())
                             .arg(baked)
                             .arg(lights.size()));
    }
    void startBake() {
        if (future_.valid()) {
            return;
        }
        try {
            if (assets_.root.empty()) {
                throw std::runtime_error("Cannot bake: open or save a project first.");
            }
            std::vector<Lightmapping::Object> objects;
            std::vector<Lightmapping::Light> lights;
            gather(objects, lights);
            if (objects.empty()) {
                throw std::runtime_error(
                    "Cannot bake: no eligible receivers. Enable Static on an active mesh or "
                    "terrain object. Animated objects and dynamic rigid bodies cannot be baked.");
            }
            if (lights.empty()) {
                throw std::runtime_error(
                    "Cannot bake: no static light sources. Select a light, set its Mode to "
                    "Static, enable it and use positive intensity.");
            }
            if (lights.size() > 128) {
                throw std::runtime_error("Cannot bake: at most 128 static light sources are "
                                         "supported.");
            }
            settings_.bounces = 0;
            bakeProgress_ = std::make_shared<Lightmapping::Progress>();
            signature_ = sceneSignature(world_);
            bakingState_ = Lightmapping::staticState(world_, assets_);
            rootPath_ = assets_.root.string();
            revision_ = modelAssetRevision;
            auto request = WorkerPool::shared().submit([objects = std::move(objects),
                                                        lights = std::move(lights),
                                                        assets = assets_,
                                                        meshes = meshes_,
                                                        settings = settings_,
                                                        progress = bakeProgress_,
                                                        state = bakingState_] {
                return Lightmapping::bake(
                    objects, lights, assets, meshes, settings, progress, state);
            });
            if (!request) {
                bakeProgress_.reset();
                status_->setText("Background queue full; try again.");
                return;
            }
            future_ = std::move(*request);
            progress_->setRange(0, 0);
            bake_->setEnabled(false);
            cancel_->setEnabled(true);
            status_->setText("Baking…");
            timer_->start(150);
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void pollBake() {
        if (!future_.valid() ||
            future_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            if (bakeProgress_ && bakeProgress_->total > 0) {
                progress_->setRange(0, int(bakeProgress_->total));
                progress_->setValue(int(bakeProgress_->done));
            }
            return;
        }
        timer_->stop();
        progress_->setRange(0, 1);
        progress_->setValue(1);
        bake_->setEnabled(true);
        cancel_->setEnabled(false);
        try {
            auto result = future_.get();
            if (bakeProgress_->cancel || assets_.root.string() != rootPath_ ||
                modelAssetRevision != revision_ || sceneSignature(world_) != signature_ ||
                Lightmapping::staticState(world_, assets_) != bakingState_) {
                status_->setText(
                    "Bake discarded: level or project changed, or the bake was cancelled. "
                    "Bake again in Edit mode.");
            } else {
                history_.commit(world_, Entity{});
                for (const auto& assignment : result->assignments) {
                    if (auto* terrain = world_.tryGet<Terrain>(assignment.entity)) {
                        if (!terrain->data.unique()) {
                            terrain->data = Terrains::makeData(*terrain->data);
                        }
                        terrain->data->lightmap = assignment.path;
                        terrain->data->revision = Terrains::nextRevision();
                    } else if (world_.has<MeshRenderer>(assignment.entity)) {
                        auto& renderer = world_.get<MeshRenderer>(assignment.entity);
                        renderer.lightmap = assignment.path;
                        renderer.lightmapGrid = assignment.grid;
                    }
                }
                const auto manifest =
                    (result->directory / "bake.json")
                        .lexically_relative(std::filesystem::weakly_canonical(assets_.root))
                        .generic_string();
                for (const auto& [entity, type] : result->lights) {
                    if (type == 0 && world_.has<DirectionalLight>(entity)) {
                        world_.get<DirectionalLight>(entity).bake = manifest;
                    } else if (type == 1 && world_.has<PointLight>(entity)) {
                        world_.get<PointLight>(entity).bake = manifest;
                    } else if (type == 2 && world_.has<SpotLight>(entity)) {
                        world_.get<SpotLight>(entity).bake = manifest;
                    }
                }
                result->keep = true;
                history_.commit(world_, Entity{});
                status_->setText(
                    "Bake complete. Save the level to persist its lightmap assignments.");
                refreshCounts();
            }
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
        bakeProgress_.reset();
    }
};
