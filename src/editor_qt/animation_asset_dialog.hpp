#pragma once
#include "animation/animation_clip.hpp"
#include "editor_qt/scene_view.hpp"
#include "materials/material_io.hpp"
#include "prefabs/prefab.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

inline void previewQtAnimationClip(QWidget* parent,
                                   AssetManager assets,
                                   const AnimationClip& clip,
                                   const std::string& prefab) {
    if (clip.model.empty() && prefab.empty()) {
        throw std::runtime_error("Property-only clips need an explicit prefab target");
    }
    World isolated;
    QDialog dialog(parent);
    dialog.setWindowTitle("Isolated animation clip preview");
    dialog.resize(1000, 760);
    auto* layout = new QVBoxLayout(&dialog);
    auto* status = new QLabel(
        "Read-only clip preview. Scripts, physics, audio and animation events are not executed. Alt+left orbit; wheel zoom.");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto* view = new QtSceneView(isolated);
    view->setAssetRoot(assets.root);
    QtEditorPreferences preferences;
    preferences.handles = false;
    view->setPreferences(preferences);
    view->reportError = [status](const QString& error) { status->setText("Renderer: " + error); };
    layout->addWidget(view);
    auto* controls = new QWidget;
    auto* transport = new QVBoxLayout(controls);
    auto* time = new QDoubleSpinBox;
    time->setDecimals(3);
    time->setRange(0, clip.duration);
    time->setSingleStep(.01);
    time->setKeyboardTracking(false);
    time->setPrefix("Time (s) ");
    transport->addWidget(time);
    auto* loop = new QCheckBox("Loop");
    loop->setChecked(true);
    transport->addWidget(loop);
    auto* play = new QPushButton("Play");
    auto* pause = new QPushButton("Pause");
    auto* stop = new QPushButton("Stop (time zero)");
    auto* reset = new QPushButton("Restore target baseline");
    auto* frame = new QPushButton("Frame target");
    for (auto* button : {play, pause, stop, reset, frame}) {
        transport->addWidget(button);
    }
    controls->setEnabled(false);
    layout->addWidget(controls);
    Entity owner{};
    std::unique_ptr<World> baseline;
    std::vector<Entity> objects;
    struct PropertyBaseline {
        Entity entity;
        const AnimationProperty* property;
        AnimationValue value;
    };
    std::vector<PropertyBaseline> propertyBaselines;
    bool initialized = false, playing = false;
    double playhead = 0;
    auto sample = [&](double seconds) -> bool {
        if (!baseline) {
            return false;
        }
        try {
            // Restore only authored transform/parent and sampled-property state;
            // do not clone a whole prefab or discard streamed GPU leases per frame.
            baseline->each<Transform>(
                [&](Entity entity, const Transform& pose) { isolated.add(entity, pose); });
            baseline->each<Parent>(
                [&](Entity entity, const Parent& parent) { isolated.add(entity, parent); });
            for (const auto& original : propertyBaselines) {
                if (!writeAnimationValue(
                        isolated, original.entity, *original.property, original.value)) {
                    throw std::runtime_error("Preview target property is no longer writable");
                }
            }
            isolated.add(owner, baseline->get<Animation>(owner));
            applyAnimationClip(isolated, owner, clip, float(seconds));
            playhead = seconds;
            view->update();
            return true;
        } catch (const std::exception& error) {
            playing = false;
            status->setText("Sampling failed: " + QString::fromUtf8(error.what()));
            return false;
        }
    };
    QObject::connect(
        time, qOverload<double>(&QDoubleSpinBox::valueChanged), &dialog, [&](double seconds) {
            playing = false;
            sample(seconds);
        });
    QObject::connect(play, &QPushButton::clicked, &dialog, [&] {
        if (playhead >= clip.duration) {
            playhead = 0;
        }
        playing = sample(playhead);
    });
    QObject::connect(pause, &QPushButton::clicked, &dialog, [&] { playing = false; });
    QObject::connect(stop, &QPushButton::clicked, &dialog, [&] {
        playing = false;
        {
            const QSignalBlocker block(time);
            time->setValue(0);
        }
        sample(0);
    });
    QObject::connect(reset, &QPushButton::clicked, &dialog, [&] {
        playing = false;
        playhead = 0;
        try {
            if (baseline) {
                auto restored = baseline->snapshot();
                isolated.adopt(std::move(*restored));
            }
        } catch (const std::exception& error) {
            status->setText("Reset failed: " + QString::fromUtf8(error.what()));
        }
        {
            const QSignalBlocker block(time);
            time->setValue(0);
        }
        view->update();
    });
    QObject::connect(frame, &QPushButton::clicked, &dialog, [&] {
        if (!objects.empty()) {
            view->setSelection(objects.front(), objects);
            view->focusSelection();
        }
    });
    QElapsedTimer clock;
    clock.start();
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        const auto seconds = std::clamp(double(clock.restart()) / 1000., 0., .25);
        if (!view->rendererReady()) {
            return;
        }
        if (!initialized) {
            initialized = true;
            try {
                if (!prefab.empty()) {
                    owner = Prefabs::spawn(assets, prefab, isolated, view->meshes(), {}, Quat{});
                } else {
                    owner = isolated.create();
                    isolated.add(owner, Transform{});
                    const auto document = modelMetadata(assets, clip.model);
                    auto add = [&](const std::string& model, const std::string& material) {
                        if (!modelAsset(model) || (!material.empty() && !materialAsset(material))) {
                            throw std::runtime_error("Invalid model part paths");
                        }
                        const auto child = isolated.create();
                        isolated.add(child, Transform{});
                        MeshRenderer mesh;
                        mesh.model = model;
                        mesh.material = material;
                        isolated.add(child, std::move(mesh));
                        if (!setParent(isolated, child, owner)) {
                            throw std::runtime_error("Cannot parent preview part");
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
                        add(clip.model, "");
                    }
                }
                if (!clip.model.empty()) {
                    bool compatible = false;
                    isolated.each<MeshRenderer>([&](Entity, const MeshRenderer& renderer) {
                        if (renderer.model == clip.model) {
                            compatible = true;
                        } else if (!renderer.model.empty()) {
                            const auto metadata = modelMetadata(assets, renderer.model);
                            if (metadata->value("settings", std::string{}) == clip.model) {
                                compatible = true;
                            }
                        }
                    });
                    if (!compatible) {
                        throw std::runtime_error(
                            "Target prefab has no renderer matching the clip's model");
                    }
                }
                Animation animation;
                animation.model = clip.model;
                isolated.add(owner, std::move(animation));
                for (const auto& track : clip.tracks) {
                    AnimationValue value{};
                    const auto* property = animationProperty(track.property);
                    if (!property ||
                        !readAnimationValue(isolated,
                                            animationTarget(isolated, owner, track.target),
                                            *property,
                                            value)) {
                        throw std::runtime_error("Unresolved track target/property: " +
                                                 track.target + " / " + track.property);
                    }
                    if (track.property.rfind("Transform.", 0) != 0) {
                        propertyBaselines.push_back(
                            {animationTarget(isolated, owner, track.target), property, value});
                    }
                }
                isolated.each<MeshRenderer, Transform>(
                    [&](Entity entity, const MeshRenderer&, const Transform&) {
                        objects.push_back(entity);
                    });
                const auto sun = isolated.create();
                isolated.add(sun, Transform{});
                DirectionalLight light;
                light.shadows = false;
                isolated.add(sun, light);
                baseline = isolated.snapshot();
                controls->setEnabled(true);
                sample(0);
                frame->click();
            } catch (const std::exception& error) {
                status->setText("Cannot preview clip: " + QString::fromUtf8(error.what()));
                timer.stop();
                return;
            }
        }
        if (playing) {
            auto next = playhead + seconds;
            if (next >= clip.duration) {
                if (loop->isChecked()) {
                    next = std::fmod(next, clip.duration);
                } else {
                    next = clip.duration;
                    playing = false;
                }
            }
            sample(next);
            {
                const QSignalBlocker block(time);
                time->setValue(playhead);
            }
        }
        view->update();
    });
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    timer.start(33);
    dialog.exec();
    timer.stop();
    view->reportError = {};
}

inline void
inspectQtAnimationClip(QWidget* parent, const AssetManager& assets, const std::string& path) {
    const auto clip = loadAnimationClip(assets, path);
    QDialog dialog(parent);
    dialog.setWindowTitle("Animation clip — read only");
    dialog.resize(850, 550);
    auto* layout = new QVBoxLayout(&dialog);
    auto* info = new QLabel(
        QString(
            "%1\nDuration: %2 s; model: %3; model clip index: %4\nTrack/key authoring belongs to the animation editor migration.")
            .arg(QString::fromStdString(path))
            .arg(clip.duration)
            .arg(QString::fromStdString(clip.model))
            .arg(clip.modelAnimation));
    info->setWordWrap(true);
    info->setTextFormat(Qt::PlainText);
    layout->addWidget(info);
    auto* tracks = new QTableWidget(int(clip.tracks.size()), 3);
    tracks->setHorizontalHeaderLabels({"Target hierarchy path", "Property", "Key count"});
    tracks->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (std::size_t i = 0; i < clip.tracks.size(); ++i) {
        tracks->setItem(
            int(i), 0, new QTableWidgetItem(QString::fromStdString(clip.tracks[i].target)));
        tracks->setItem(
            int(i), 1, new QTableWidgetItem(QString::fromStdString(clip.tracks[i].property)));
        tracks->setItem(
            int(i),
            2,
            new QTableWidgetItem(QString::number(qulonglong(clip.tracks[i].keys.size()))));
    }
    layout->addWidget(tracks);
    auto* previewModel = new QPushButton("Preview referenced model…");
    previewModel->setEnabled(!clip.model.empty());
    layout->addWidget(previewModel);
    auto* previewPrefab = new QPushButton("Choose prefab preview target…");
    layout->addWidget(previewPrefab);
    QObject::connect(previewModel, &QPushButton::clicked, &dialog, [&] {
        try {
            previewQtAnimationClip(&dialog, assets, clip, "");
        } catch (const std::exception& error) {
            info->setText("Preview unavailable: " + QString::fromUtf8(error.what()));
        }
    });
    QObject::connect(previewPrefab, &QPushButton::clicked, &dialog, [&] {
        try {
            const auto chosen =
                QFileDialog::getOpenFileName(&dialog,
                                             "Choose project prefab target",
                                             QString::fromStdString(assets.root.u8string()),
                                             "Prefab (*.prefab)");
            if (chosen.isEmpty()) {
                return;
            }
            const auto relative =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                    .lexically_relative(std::filesystem::weakly_canonical(assets.root));
            if (relative.empty() || relative.is_absolute() || *relative.begin() == ".." ||
                !Prefabs::asset(relative.generic_string())) {
                throw std::runtime_error("Choose a prefab inside this project's Assets folder");
            }
            (void)assets.resolve(relative.generic_string());
            previewQtAnimationClip(&dialog, assets, clip, relative.generic_string());
        } catch (const std::exception& error) {
            info->setText("Preview unavailable: " + QString::fromUtf8(error.what()));
        }
    });
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}
