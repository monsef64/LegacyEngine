#pragma once
#include "animation/animation_clip.hpp"
#include "animation/animator_controller.hpp"
#include "assets/texture_preview.hpp"
#include "editor_qt/asset_creation.hpp"
#include "editor_qt/scene_view.hpp"
#include "editor_qt/texture_document.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "prefabs/prefab.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QGraphicsPixmapItem>
#include <QGraphicsView>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

inline void viewQtImage(QWidget* parent, const std::filesystem::path& file) {
    QtTextureDocument document;
    if (textureAsset(file.generic_string())) {
        document = loadQtTextureDocument(file);
    } else {
        QImageReader reader(QString::fromStdString(file.u8string()));
        reader.setAutoTransform(true);
        document.image = reader.read();
        if (document.image.isNull()) {
            throw std::runtime_error(reader.errorString().toStdString());
        }
        document.width = document.image.width();
        document.height = document.image.height();
    }
    const auto image = document.display(0, 2.2);
    QDialog dialog(parent);
    dialog.setWindowTitle("Texture viewer");
    dialog.resize(850, 650);
    auto* layout = new QVBoxLayout(&dialog);
    auto* info =
        new QLabel(QString::fromStdString(file.filename().u8string()) +
                   QString(" — %1 × %2; read-only").arg(image.width()).arg(image.height()));
    layout->addWidget(info);
    QGraphicsScene scene;
    auto* pixels = scene.addPixmap(QPixmap::fromImage(image));
    auto* view = new QGraphicsView(&scene);
    view->setDragMode(QGraphicsView::ScrollHandDrag);
    layout->addWidget(view);
    if (document.highDynamicRange()) {
        auto* note = new QLabel(
            "HDR display only: exposure → Reinhard tone map → gamma. Original linear samples/file remain unchanged.");
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* exposure = new QDoubleSpinBox;
        exposure->setRange(-20, 20);
        exposure->setSingleStep(.25);
        exposure->setPrefix("Exposure (EV) ");
        auto* gamma = new QDoubleSpinBox;
        gamma->setRange(.1, 5);
        gamma->setSingleStep(.1);
        gamma->setValue(2.2);
        gamma->setPrefix("Gamma ");
        exposure->setKeyboardTracking(false);
        gamma->setKeyboardTracking(false);
        layout->addWidget(exposure);
        layout->addWidget(gamma);
        auto redisplay = [&document, pixels, exposure, gamma, info] {
            try {
                pixels->setPixmap(
                    QPixmap::fromImage(document.display(exposure->value(), gamma->value())));
            } catch (const std::exception& error) {
                info->setText("Display unchanged: " + QString::fromUtf8(error.what()));
            }
        };
        QObject::connect(
            exposure, qOverload<double>(&QDoubleSpinBox::valueChanged), &dialog, redisplay);
        QObject::connect(
            gamma, qOverload<double>(&QDoubleSpinBox::valueChanged), &dialog, redisplay);
    }
    auto* fit = new QPushButton("Fit");
    auto* actual = new QPushButton("1:1");
    layout->addWidget(fit);
    layout->addWidget(actual);
    auto fitImage = [&] { view->fitInView(scene.itemsBoundingRect(), Qt::KeepAspectRatio); };
    QObject::connect(fit, &QPushButton::clicked, &dialog, fitImage);
    QObject::connect(actual, &QPushButton::clicked, &dialog, [view] { view->resetTransform(); });
    QTimer::singleShot(0, &dialog, fitImage);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
    view->setScene(nullptr);
}

inline void viewQtSceneAsset(QWidget* parent, AssetManager assets, const std::string& path) {
    // World outlives the dialog and its GL view, including context cleanup.
    World isolated;
    QDialog dialog(parent);
    dialog.resize(1000, 740);
    dialog.setWindowTitle(QString::fromStdString(path));
    auto* layout = new QVBoxLayout(&dialog);
    auto* info = new QLabel(
        "Isolated read-only asset viewer. Alt+left orbit, right-drag free-look, middle-drag pan, wheel zoom. No scene placement, script/physics execution or generated thumbnails.");
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* view = new QtSceneView(isolated);
    QtEditorPreferences preferences;
    preferences.handles = false;
    preferences.icons = false; // Asset artwork only, no component icons.
    view->setPreferences(preferences);
    view->setAssetRoot(assets.root);
    view->reportError = [info](const QString& error) { info->setText("Viewer: " + error); };
    layout->addWidget(view);
    std::vector<Entity> objects;
    auto* focus = new QPushButton("Frame asset");
    focus->setEnabled(false);
    layout->addWidget(focus);
    QObject::connect(focus, &QPushButton::clicked, &dialog, [view, &objects] {
        if (!objects.empty()) {
            view->setSelection(objects.front(), objects);
            view->focusSelection();
        }
    });
    auto* animationControls = new QGroupBox("Model animation");
    auto* animationLayout = new QVBoxLayout(animationControls);
    auto* clips = new QComboBox;
    animationLayout->addWidget(clips);
    auto* time = new QDoubleSpinBox;
    time->setDecimals(3);
    time->setSingleStep(.01);
    time->setKeyboardTracking(false);
    time->setPrefix("Time (s) ");
    animationLayout->addWidget(time);
    auto* transport = new QHBoxLayout;
    auto* play = new QPushButton("Play");
    auto* pause = new QPushButton("Pause");
    auto* stop = new QPushButton("Stop");
    auto* bind = new QPushButton("Bind pose");
    for (auto* button : {play, pause, stop, bind}) {
        transport->addWidget(button);
    }
    animationLayout->addLayout(transport);
    auto* loop = new QCheckBox("Loop");
    loop->setChecked(true);
    animationLayout->addWidget(loop);
    auto* speed = new QDoubleSpinBox;
    speed->setRange(.05, 4);
    speed->setValue(1);
    speed->setSingleStep(.05);
    speed->setPrefix("Playback speed × ");
    animationLayout->addWidget(speed);
    auto* blend = new QCheckBox("Blend clip changes");
    blend->setChecked(true);
    auto* fadeSeconds = new QDoubleSpinBox;
    fadeSeconds->setRange(0, 5);
    fadeSeconds->setDecimals(3);
    fadeSeconds->setValue(.25);
    fadeSeconds->setSingleStep(.05);
    fadeSeconds->setPrefix("Cross-fade (s) ");
    animationLayout->addWidget(blend);
    animationLayout->addWidget(fadeSeconds);
    auto* exportClip = new QPushButton("Export selected clip reference (.leanim)…");
    exportClip->setToolTip(
        "Pauses playback and creates a new model-referencing clip asset. Does not bake animation keys, trim, or export the current cross-fade.");
    animationLayout->addWidget(exportClip);
    animationControls->hide();
    layout->addWidget(animationControls);
    Entity animationOwner{};
    std::vector<float> durations;
    bool playing = false;
    double playbackTime = 0, fadeDuration = 0, fadeElapsed = 0, sourceDuration = 0;
    std::shared_ptr<const Json> animationDocument;
    std::filesystem::file_time_type animationSourceStamp{};
    std::uintmax_t animationSourceBytes = 0;
    struct PropertyBaseline {
        Entity entity;
        const AnimationProperty* property = nullptr;
        AnimationValue value{};
    };
    struct PrefabClip {
        Entity owner{};
        AnimationClip clip;
        std::string path;
        QString label;
        std::vector<PropertyBaseline> properties;
    };
    std::vector<PrefabClip> prefabClips;
    std::unique_ptr<World> prefabBaseline;
    bool prefabAnimation = false;
    Entity prefabRoot{};
    auto clearBlend = [&] {
        fadeDuration = fadeElapsed = 0;
        if (auto* animation = isolated.tryGet<Animation>(animationOwner)) {
            animation->blendWeight = 1;
            animation->blendSourceAnimation = -1;
            animation->blendFrozenPose.clear();
        }
    };
    auto restorePrefab = [&](const PrefabClip& entry) {
        if (!prefabBaseline) {
            throw std::runtime_error("Missing prefab animation baseline");
        }
        prefabBaseline->each<Transform>(
            [&](Entity entity, const Transform& pose) { isolated.add(entity, pose); });
        prefabBaseline->each<Parent>(
            [&](Entity entity, const Parent& parent) { isolated.add(entity, parent); });
        prefabBaseline->each<Animation>(
            [&](Entity entity, const Animation& animation) { isolated.add(entity, animation); });
        for (const auto& original : entry.properties) {
            if (!writeAnimationValue(
                    isolated, original.entity, *original.property, original.value)) {
                throw std::runtime_error("Preview target property is no longer writable");
            }
        }
    };
    auto applyTime = [&](double seconds) {
        playbackTime = seconds;
        if (prefabAnimation) {
            const int index = clips->currentIndex();
            if (index < 0 || std::size_t(index) >= prefabClips.size()) {
                return;
            }
            try {
                const auto& entry = prefabClips[std::size_t(index)];
                animationOwner = entry.owner;
                restorePrefab(entry);
                applyAnimationClip(isolated, entry.owner, entry.clip, float(seconds));
                if (auto* animation = isolated.tryGet<Animation>(entry.owner)) {
                    animation->duration = entry.clip.duration;
                }
                view->update();
            } catch (const std::exception& error) {
                playing = false;
                info->setText("Prefab animation sampling failed: " +
                              QString::fromUtf8(error.what()));
            }
            return;
        }
        if (!isolated.has<Animation>(animationOwner)) {
            return;
        }
        auto& animation = isolated.get<Animation>(animationOwner);
        animation.time = float(seconds);
        animation.modelAnimation = clips->currentIndex();
        animation.poseActive = true;
        view->update();
    };
    QObject::connect(
        time, qOverload<double>(&QDoubleSpinBox::valueChanged), &dialog, [&](double seconds) {
            playing = false;
            clearBlend();
            applyTime(seconds);
        });
    QObject::connect(
        clips, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, [&](int index) {
            if (index < 0 || std::size_t(index) >= durations.size()) {
                return;
            }
            if (prefabAnimation) {
                playing = false;
                clearBlend();
                sourceDuration = fadeDuration = fadeElapsed = 0;
                try {
                    if (!prefabBaseline) {
                        throw std::runtime_error("Missing prefab animation baseline");
                    }
                    isolated.restore(*prefabBaseline);
                    animationOwner = prefabClips[std::size_t(index)].owner;
                    {
                        const QSignalBlocker blocker(time);
                        time->setRange(0, durations[std::size_t(index)]);
                        time->setValue(0);
                    }
                    applyTime(0);
                } catch (const std::exception& error) {
                    info->setText("Prefab clip change failed: " + QString::fromUtf8(error.what()));
                    const QSignalBlocker blocker(clips);
                    clips->setCurrentIndex(0);
                }
                return;
            }
            try {
                auto& animation = isolated.get<Animation>(animationOwner);
                auto staged = animation;
                const int oldClip = animation.modelAnimation;
                const bool fading = blend->isChecked() && playing && animation.poseActive &&
                                    fadeSeconds->value() > 0 && oldClip >= 0 &&
                                    std::size_t(oldClip) < durations.size();
                if (fading) {
                    if (!animationDocument) {
                        throw std::runtime_error("Missing animation metadata");
                    }
                    if (animation.blendWeight < 1) {
                        auto source = animation.blendFrozenPose.empty()
                                          ? modelLocalTRS(*animationDocument,
                                                          animation.blendSourceAnimation,
                                                          animation.blendSourceTime)
                                          : animation.blendFrozenPose;
                        auto target =
                            modelLocalTRS(*animationDocument, oldClip, float(playbackTime));
                        if (source.size() != target.size()) {
                            throw std::runtime_error("Incompatible blend pose sizes");
                        }
                        for (std::size_t node = 0; node < target.size(); ++node) {
                            const auto weight = animation.blendWeight;
                            target[node] = {
                                source[node].position +
                                    (target[node].position - source[node].position) * weight,
                                source[node].scale +
                                    (target[node].scale - source[node].scale) * weight,
                                nlerp(source[node].rotation, target[node].rotation, weight)};
                        }
                        staged.blendFrozenPose = std::move(target);
                    } else {
                        staged.blendFrozenPose.clear();
                    }
                    staged.blendSourceAnimation = oldClip;
                    staged.blendSourceTime = float(playbackTime);
                    staged.blendWeight = 0;
                } else {
                    staged.blendFrozenPose.clear();
                    staged.blendWeight = 1;
                    staged.blendSourceAnimation = -1;
                }
                animation = std::move(staged);
                sourceDuration = fading ? durations[std::size_t(oldClip)] : 0;
                fadeDuration =
                    fading ? std::min(fadeSeconds->value(), double(durations[std::size_t(index)]))
                           : 0;
                fadeElapsed = 0;
                {
                    const QSignalBlocker blocker(time);
                    time->setRange(0, durations[std::size_t(index)]);
                    time->setValue(0);
                }
                applyTime(0);
            } catch (const std::exception& error) {
                info->setText("Clip change failed: " + QString::fromUtf8(error.what()));
                const auto* animation = isolated.tryGet<Animation>(animationOwner);
                const QSignalBlocker blocker(clips);
                clips->setCurrentIndex(
                    animation && animation->modelAnimation >= 0 ? animation->modelAnimation : 0);
            }
        });
    QObject::connect(play, &QPushButton::clicked, &dialog, [&] {
        if (time->value() >= time->maximum()) {
            const QSignalBlocker blocker(time);
            time->setValue(0);
        }
        applyTime(time->value());
        playing = true;
    });
    QObject::connect(pause, &QPushButton::clicked, &dialog, [&] { playing = false; });
    QObject::connect(stop, &QPushButton::clicked, &dialog, [&] {
        playing = false;
        clearBlend();
        {
            const QSignalBlocker blocker(time);
            time->setValue(0);
        }
        applyTime(0);
    });
    QObject::connect(bind, &QPushButton::clicked, &dialog, [&] {
        playing = false;
        clearBlend();
        {
            const QSignalBlocker blocker(time);
            time->setValue(0);
        }
        playbackTime = 0;
        if (prefabAnimation) {
            try {
                if (!prefabBaseline) {
                    throw std::runtime_error("Missing prefab animation baseline");
                }
                isolated.restore(*prefabBaseline);
            } catch (const std::exception& error) {
                info->setText("Prefab bind pose failed: " + QString::fromUtf8(error.what()));
            }
        } else if (auto* animation = isolated.tryGet<Animation>(animationOwner)) {
            animation->poseActive = false;
        }
        view->update();
    });
    QObject::connect(exportClip, &QPushButton::clicked, &dialog, [&] {
        try {
            const int index = clips->currentIndex();
            if (index < 0 || std::size_t(index) >= durations.size() || !animationDocument) {
                throw std::runtime_error("Choose a valid model clip first");
            }
            playing = false;
            const auto modelFile = assets.resolve(assetContainerPath(path).generic_string());
            if (std::filesystem::last_write_time(modelFile) != animationSourceStamp ||
                std::filesystem::file_size(modelFile) != animationSourceBytes) {
                throw std::runtime_error(
                    "Model changed since opening; reopen the viewer before exporting");
            }
            auto suggested = std::filesystem::path(path).filename();
            suggested.replace_extension(".leanim");
            const auto chosen = QFileDialog::getSaveFileName(
                &dialog,
                "Export selected model clip reference — new file only",
                QString::fromStdString((assets.root / suggested).u8string()),
                "Animation clip (*.leanim)",
                nullptr,
                QFileDialog::DontConfirmOverwrite);
            if (chosen.isEmpty()) {
                return;
            }
            const auto root = std::filesystem::weakly_canonical(assets.root);
            const auto destination =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()));
            const auto relative = destination.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() || *relative.begin() == ".." ||
                !animationAsset(relative.generic_string())) {
                throw std::runtime_error(
                    "Choose a new .leanim inside this project's Assets folder");
            }
            (void)assets.resolve(relative.generic_string());
            // The picker runs a nested event loop; recheck the referenced model
            // before writing, not only before opening the file chooser.
            if (std::filesystem::last_write_time(modelFile) != animationSourceStamp ||
                std::filesystem::file_size(modelFile) != animationSourceBytes) {
                throw std::runtime_error(
                    "Model changed while choosing a filename; reopen the viewer");
            }
            AnimationClip clip;
            clip.model = path;
            clip.modelAnimation = index;
            clip.duration = durations[std::size_t(index)];
            QtAssetCreation::writeNew(destination, encodeAnimationClip(clip).dump(2));
            ++modelAssetRevision;
            info->setText(
                "Created " + QString::fromStdString(relative.generic_string()) +
                ". References the model and selected clip index; no scene assignment was changed.");
        } catch (const std::exception& error) {
            info->setText("Clip export not completed: " + QString::fromUtf8(error.what()));
        }
    });
    QElapsedTimer clock;
    clock.start();
    QTimer timer;
    bool loaded = false;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        const double elapsed = std::clamp(double(clock.restart()) / 1000., 0., .25);
        if (!view->rendererReady()) {
            return;
        }
        if (!loaded) {
            loaded = true;
            try {
                if (Prefabs::asset(path)) {
                    prefabRoot = Prefabs::spawn(assets, path, isolated, view->meshes(), {}, Quat{});
                } else {
                    const auto sourceFile =
                        assets.resolve(assetContainerPath(path).generic_string());
                    animationSourceStamp = std::filesystem::last_write_time(sourceFile);
                    animationSourceBytes = std::filesystem::file_size(sourceFile);
                    const auto document = modelMetadata(assets, path);
                    animationDocument = document;
                    animationOwner = isolated.create();
                    isolated.add(animationOwner, Transform{});
                    Animation animation;
                    animation.model = path;
                    isolated.add(animationOwner, std::move(animation));
                    if (document->contains("animations")) {
                        const auto& animations = document->at("animations");
                        if (!animations.is_array() || animations.size() > 256) {
                            throw std::runtime_error("Invalid model animation list");
                        }
                        QStringList names;
                        for (const auto& clip : animations) {
                            const auto name = clip.at("name").get<std::string>();
                            const auto duration = clip.at("duration").get<float>();
                            if (name.size() > 4096 || !std::isfinite(duration) || duration <= 0 ||
                                duration > 86400) {
                                throw std::runtime_error("Invalid model animation metadata");
                            }
                            names.append(QString::fromStdString(name));
                            durations.push_back(duration);
                        }
                        {
                            const QSignalBlocker blocker(clips);
                            clips->addItems(names);
                        }
                        if (!durations.empty()) {
                            const QSignalBlocker blocker(time);
                            time->setRange(0, durations.front());
                            animationControls->show();
                        }
                    }
                    auto add = [&](const std::string& mesh, const std::string& material) {
                        if (!modelAsset(mesh) || (!material.empty() && !materialAsset(material))) {
                            throw std::runtime_error("Invalid model part paths");
                        }
                        (void)assets.resolve(assetContainerPath(mesh).generic_string());
                        const auto entity = isolated.create();
                        isolated.add(entity, Transform{});
                        MeshRenderer renderer;
                        renderer.model = mesh;
                        renderer.material = material;
                        isolated.add(entity, std::move(renderer));
                        if (!setParent(isolated, entity, animationOwner)) {
                            throw std::runtime_error("Cannot attach model part to preview root");
                        }
                    };
                    if (document->at("version") == 2) {
                        const auto& parts = document->at("parts");
                        if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
                            throw std::runtime_error("Invalid model parts");
                        }
                        for (const auto& part : parts) {
                            add(part.at("mesh").get<std::string>(),
                                part.value("material", std::string{}));
                        }
                    } else {
                        add(path, "");
                    }
                }
                isolated.each<MeshRenderer, Transform>(
                    [&](Entity entity, const MeshRenderer&, const Transform&) {
                        objects.push_back(entity);
                    });
                // Add lighting after recording asset objects for framing.
                const auto sun = isolated.create();
                isolated.add(sun, Transform{});
                DirectionalLight light;
                light.shadows = false;
                light.intensity = 1.5f;
                isolated.add(sun, light);
                focus->setEnabled(!objects.empty());
                focus->click();
                if (prefabRoot != Entity{}) {
                    prefabAnimation = true;
                    QStringList issues;
                    auto belongsTo = [&](Entity entity, Entity ancestor) {
                        for (int depth = 0; depth < 4096 && isolated.alive(entity); ++depth) {
                            if (entity == ancestor) {
                                return true;
                            }
                            const auto* parent = isolated.tryGet<Parent>(entity);
                            if (!parent) {
                                return false;
                            }
                            entity = parent->entity;
                        }
                        return false;
                    };
                    auto objectPath = [&](Entity entity) {
                        std::vector<QString> parts;
                        auto current = entity;
                        for (int depth = 0;
                             depth < 4096 && isolated.alive(current) && current != prefabRoot;
                             ++depth) {
                            const auto* name = isolated.tryGet<ObjectName>(current);
                            parts.push_back(name && !name->value.empty()
                                                ? QString::fromStdString(name->value)
                                                : QString("Unnamed"));
                            const auto* parent = isolated.tryGet<Parent>(current);
                            if (!parent) {
                                break;
                            }
                            current = parent->entity;
                        }
                        std::reverse(parts.begin(), parts.end());
                        QString path = parts.empty() ? "root" : parts.front();
                        for (std::size_t i = 1; i < parts.size(); ++i) {
                            path += "/" + parts[i];
                        }
                        return path + " #" + QString::number(entity.index);
                    };
                    auto addClipEntry = [&](Entity owner,
                                            const std::string& clipPath,
                                            const QString& description) {
                        if (!animationAsset(clipPath)) {
                            throw std::runtime_error("Assigned animation is not a .leanim asset");
                        }
                        PrefabClip entry;
                        entry.owner = owner;
                        entry.path = clipPath;
                        entry.clip = loadAnimationClip(assets, clipPath);
                        if (!entry.clip.model.empty()) {
                            bool compatible = false;
                            isolated.each<MeshRenderer>(
                                [&](Entity entity, const MeshRenderer& renderer) {
                                    if (compatible || !belongsTo(entity, owner) ||
                                        renderer.model.empty()) {
                                        return;
                                    }
                                    if (renderer.model == entry.clip.model) {
                                        compatible = true;
                                        return;
                                    }
                                    try {
                                        const auto metadata = modelMetadata(assets, renderer.model);
                                        if (metadata->value("settings", std::string{}) ==
                                            entry.clip.model) {
                                            compatible = true;
                                        }
                                    } catch (const std::exception&) {
                                        // Another renderer may still match the clip.
                                    }
                                });
                            if (!compatible) {
                                throw std::runtime_error(
                                    "No renderer under this animation owner matches the clip model");
                            }
                        }
                        for (const auto& track : entry.clip.tracks) {
                            const auto target = animationTarget(isolated, owner, track.target);
                            const auto* property = animationProperty(track.property);
                            AnimationValue value{};
                            if (!property || !isolated.alive(target) ||
                                !readAnimationValue(isolated, target, *property, value)) {
                                throw std::runtime_error("Unresolved track target/property: " +
                                                         track.target + " / " + track.property);
                            }
                            if (track.property.rfind("Transform.", 0) != 0) {
                                entry.properties.push_back({target, property, value});
                            }
                        }
                        entry.label = objectPath(owner) + description +
                                      QString::fromStdString(
                                          std::filesystem::path(entry.path).filename().u8string());
                        prefabClips.push_back(std::move(entry));
                    };
                    isolated.each<Animation>([&](Entity owner, const Animation& animation) {
                        if (animation.clip.empty()) {
                            return;
                        }
                        try {
                            addClipEntry(owner, animation.clip, " — ");
                        } catch (const std::exception& error) {
                            issues << objectPath(owner) + ": " + QString::fromUtf8(error.what());
                        }
                    });
                    isolated.each<Animator>([&](Entity owner, const Animator& animator) {
                        if (animator.controller.empty()) {
                            return;
                        }
                        try {
                            const auto definition =
                                Animators::loadController(assets, animator.controller);
                            if (!isolated.has<Animation>(owner)) {
                                isolated.add(owner, Animation{});
                            }
                            for (const auto& state : definition->states) {
                                if (state.clip.empty()) {
                                    continue;
                                }
                                try {
                                    addClipEntry(owner,
                                                 state.clip,
                                                 " — Animator state '" +
                                                     QString::fromStdString(state.name) + "' — ");
                                } catch (const std::exception& error) {
                                    issues << objectPath(owner) + " / Animator state '" +
                                                  QString::fromStdString(state.name) +
                                                  "': " + QString::fromUtf8(error.what());
                                }
                            }
                        } catch (const std::exception& error) {
                            issues << objectPath(owner) +
                                          " / Animator: " + QString::fromUtf8(error.what());
                        }
                    });
                    if (!prefabClips.empty()) {
                        for (const auto& entry : prefabClips) {
                            durations.push_back(entry.clip.duration);
                        }
                        prefabBaseline = isolated.snapshot();
                        {
                            const QSignalBlocker blocker(clips);
                            clips->clear();
                            for (const auto& entry : prefabClips) {
                                clips->addItem(entry.label);
                            }
                        }
                        animationControls->setTitle("Prefab animation");
                        clips->setToolTip(
                            "Assigned prefab animation owners and clips. Animator states are previewed individually; controller transitions and parameters are not executed.");
                        exportClip->hide();
                        blend->hide();
                        fadeSeconds->hide();
                        animationControls->show();
                        animationOwner = prefabClips.front().owner;
                        {
                            const QSignalBlocker blocker(time);
                            time->setRange(0, durations.front());
                            time->setValue(0);
                        }
                        applyTime(0);
                    }
                    if (!issues.isEmpty()) {
                        info->setText("Some assigned animation clips cannot be previewed:\n" +
                                      issues.join('\n'));
                    }
                }
            } catch (const std::exception& error) {
                info->setText("Cannot display asset: " + QString::fromUtf8(error.what()));
                playing = false;
                animationControls->hide();
                timer.stop();
                return;
            }
        }
        if (playing && !durations.empty()) {
            double seconds = playbackTime + elapsed * speed->value();
            if (seconds >= time->maximum()) {
                if (loop->isChecked()) {
                    seconds = std::fmod(seconds, time->maximum());
                } else {
                    seconds = time->maximum();
                    playing = false;
                }
            }
            {
                const QSignalBlocker blocker(time);
                time->setValue(seconds);
            }
            if (fadeDuration > 0) {
                auto& animation = isolated.get<Animation>(animationOwner);
                const auto delta = elapsed * speed->value();
                fadeElapsed += delta;
                animation.blendWeight = float(std::min(1., fadeElapsed / fadeDuration));
                if (animation.blendFrozenPose.empty()) {
                    double sourceTime = animation.blendSourceTime + delta;
                    if (sourceDuration > 0 && sourceTime >= sourceDuration) {
                        sourceTime = loop->isChecked() ? std::fmod(sourceTime, sourceDuration)
                                                       : sourceDuration;
                    }
                    animation.blendSourceTime = float(sourceTime);
                }
                if (animation.blendWeight >= 1) {
                    clearBlend();
                }
            }
            applyTime(seconds);
        }
        view->update(); // Poll demand-driven model uploads without running gameplay.
    });
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    timer.start(33);
    dialog.exec();
    timer.stop();
    view->reportError = {};
}
