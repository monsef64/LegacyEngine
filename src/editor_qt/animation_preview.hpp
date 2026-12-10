#pragma once
#include "animation/animation_clip.hpp"
#include "assets/subasset.hpp"
#include "core/hierarchy.hpp"
#include "editor_qt/editor_preferences.hpp"
#include "editor_qt/scene_view.hpp"
#include "lighting/light.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "prefabs/prefab.hpp"
#include "rendering/renderer.hpp"
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

// 3D preview for the animation clip editor. The clip is sampled onto an
// isolated copy of the edited scene object, or of the clip's referenced model,
// so scrubbing never changes the scene, runs scripts or steps physics (the
// legacy window behaved the same way). The owning dialog supplies the clip
// through `clip` and calls rebuild() when the document is loaded or its
// subject changes, and sample() whenever the pose may have changed.
class QtAnimationPreview final : public QWidget {
  public:
    std::function<const AnimationClip&()> clip;

    QtAnimationPreview(QWidget* parent, const AssetManager& assets)
        : QWidget(parent), assets_(assets) {
        setMinimumWidth(240);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* hint = new QLabel(
            "3D preview on an isolated copy: Alt+left-drag orbits, right-drag free-looks, "
            "middle-drag pans, and the wheel zooms. Nothing here changes the scene.");
        hint->setWordWrap(true);
        layout->addWidget(hint);
        note_ = new QLabel;
        note_->setWordWrap(true);
        layout->addWidget(note_);
        // The view references this world for its whole life: the world is
        // created before the view and the view is deleted first (see below).
        working_ = std::make_unique<World>();
        view_ = new QtSceneView(*working_, this);
        QtEditorPreferences preferences;
        preferences.handles = false; // Read-only preview: no gizmos or icons.
        preferences.icons = false;
        view_->setPreferences(preferences);
        view_->setAssetRoot(assets_.root);
        view_->reportError = [this](const QString& error) { showError(error); };
        layout->addWidget(view_, 1);
        auto* controls = new QHBoxLayout;
        auto* frame = new QPushButton("Frame");
        unanimated_ = new QCheckBox("Show unanimated pose");
        controls->addWidget(frame);
        controls->addWidget(unanimated_);
        controls->addStretch();
        layout->addLayout(controls);
        connect(frame, &QPushButton::clicked, this, [this] { frameSubject(); });
        connect(unanimated_, &QCheckBox::toggled, this, [this] { sample(time_); });
        auto* timer = new QTimer(this);
        timer->setInterval(33);
        connect(timer, &QTimer::timeout, this, [this] { tick(); });
        timer->start();
    }
    ~QtAnimationPreview() override {
        // The GL view clears renderer leases through the world it references.
        delete view_;
        view_ = nullptr;
    }

    // Rebuilds the untouched preview subject for the current clip. Transform
    // clips play on a copy of `owner` taken from `scene`; a clip that
    // references a model always plays on that model.
    void rebuild(World* scene, Entity owner) {
        framed_ = false;
        framesAtBuild_ = view_->renderedFrames();
        base_.reset();
        note_->clear();
        auto base = std::make_unique<World>();
        try {
            const auto& data = currentClip();
            if (!data.model.empty()) {
                buildModelSubject(*base, data.model);
            } else if (scene && scene->alive(owner)) {
                owner_ = Prefabs::clone(*scene, owner, *base);
            } else {
                working_->restore(*base);
                note_->setText("Nothing to preview. Open the clip with a scene object selected: "
                               "transform tracks then play on a copy of that object. A clip that "
                               "references a model is previewed on the model.");
                return;
            }
            // Same preview lighting as the legacy window and the model viewer.
            const auto sun = base->create();
            base->add(sun, Transform{});
            DirectionalLight light;
            light.shadows = false;
            light.intensity = 1.5f;
            base->add(sun, std::move(light));
            base_ = std::move(base);
            sample(time_);
        } catch (const std::exception& error) {
            const World empty;
            working_->restore(empty);
            showError("Cannot build the preview: " + QString::fromUtf8(error.what()));
        }
    }

    // Poses the working copy at `time`: the untouched subject, then the clip.
    void sample(float time) {
        time_ = time;
        if (!base_) {
            return;
        }
        try {
            working_->restore(*base_);
            if (!unanimated_->isChecked()) {
                const auto& data = currentClip();
                applyAnimationClip(*working_, owner_, data, time);
                if (auto* animation = working_->tryGet<Animation>(owner_)) {
                    animation->duration = data.duration;
                }
            }
            view_->update();
        } catch (const std::exception& error) {
            showError("Cannot preview the clip: " + QString::fromUtf8(error.what()));
        }
    }

    // Frames the untouched subject in world space, the way the legacy window
    // did; the view's own focus ignores parent transforms.
    void frameSubject() {
        if (!base_ || !view_->rendererReady()) {
            return;
        }
        bool any = false;
        Vec3 low{}, high{};
        auto include = [&](Vec3 p) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) {
                return;
            }
            if (any) {
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            } else {
                low = high = p;
                any = true;
            }
        };
        updateHierarchy(*base_);
        base_->eachReadOnly<Transform, MeshRenderer>(
            [&](Entity, const Transform& pose, const MeshRenderer& mesh) {
                Vec3 a{}, b{};
                bool valid = false;
                try {
                    // Model bounds may need a synchronous upload, so the query
                    // runs with the view's context current.
                    valid = view_->withCurrentContext([&](Renderer& renderer) {
                        return mesh.model.empty() ? renderer.meshBounds(mesh.mesh, a, b)
                                                  : renderer.modelBounds(assets_, mesh.model, a, b);
                    });
                } catch (const std::exception&) {
                    // A missing or malformed model must not hide the other parts.
                }
                if (valid) {
                    for (int corner = 0; corner < 8; ++corner) {
                        include(pose.position + rotateVector(pose.rotation,
                                                             Vec3{corner & 1 ? b.x : a.x,
                                                                  corner & 2 ? b.y : a.y,
                                                                  corner & 4 ? b.z : a.z} *
                                                                 pose.scale));
                    }
                }
            });
        auto camera = view_->camera();
        const float aspect = float(std::max(1, view_->width())) / std::max(1, view_->height());
        if (any) {
            const Vec3 span = high - low;
            camera.focus(
                (low + high) * .5f, std::max(.05f, std::sqrt(dot(span, span)) * .5f), aspect);
        } else if (const auto* pose = base_->tryGet<Transform>(owner_)) {
            camera.focus(pose->position, 1.f, aspect);
        } else {
            return;
        }
        view_->setCamera(camera);
    }

  private:
    const AnimationClip& currentClip() const {
        static const AnimationClip empty;
        return clip ? clip() : empty;
    }
    void showError(const QString& message) {
        note_->setText(message);
    }
    // A model-referencing clip plays on the model itself, built like the model
    // viewer builds it: an Animation owner with the model's parts attached.
    void buildModelSubject(World& world, const std::string& model) {
        owner_ = world.create();
        world.add(owner_, Transform{});
        Animation animation;
        animation.model = model;
        world.add(owner_, std::move(animation));
        const auto document = modelMetadata(assets_, model);
        auto addPart = [&](const std::string& mesh, const std::string& material) {
            if (!modelAsset(mesh) || (!material.empty() && !materialAsset(material))) {
                throw std::runtime_error("Invalid model part paths");
            }
            (void)assets_.resolve(assetContainerPath(mesh).generic_string());
            const auto entity = world.create();
            world.add(entity, Transform{});
            MeshRenderer renderer;
            renderer.model = mesh;
            renderer.material = material;
            world.add(entity, std::move(renderer));
            // Qualified: QWidget::setParent would otherwise hide the engine's helper.
            if (!::setParent(world, entity, owner_)) {
                throw std::runtime_error("Cannot attach model part to preview root");
            }
        };
        if (document->at("version") == 2) {
            const auto& parts = document->at("parts");
            if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
                throw std::runtime_error("Invalid model parts");
            }
            for (const auto& part : parts) {
                addPart(part.at("mesh").get<std::string>(), part.value("material", std::string{}));
            }
        } else {
            addPart(model, "");
        }
    }
    void tick() {
        if (!isVisible() || !view_ || !view_->rendererReady()) {
            return;
        }
        // Primitive handles are rebound by the first paint of the new subject.
        if (!framed_ && view_->renderedFrames() > framesAtBuild_) {
            framed_ = true;
            frameSubject();
        }
        view_->update(); // Polls demand-driven model uploads; nothing steps gameplay.
    }

    AssetManager assets_;
    std::unique_ptr<World> base_;    // Untouched subject plus preview lighting.
    std::unique_ptr<World> working_; // Posed copy; the view draws this one.
    QtSceneView* view_ = nullptr;
    QLabel* note_ = nullptr;
    QCheckBox* unanimated_ = nullptr;
    Entity owner_{};
    float time_ = 0;
    std::uint64_t framesAtBuild_ = 0;
    bool framed_ = false;
};
