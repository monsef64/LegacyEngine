#pragma once
#include "animation/animation_clip.hpp"
#include "editor_qt/animation_preview.hpp"
#include "editor_qt/animation_timeline.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <filesystem>
#include <string>

// Native animation clip editor. Clips are project .leanim assets: this dialog
// edits the duration, the tracks (target object + animated property) and each
// track's keys, then saves through the engine's own encoder so the file stays
// interchangeable with the legacy editor. `scene`/`owner` is the object selected
// in the scene when the clip was opened: transform clips are previewed on a copy
// of it (clips referencing a model are previewed on the model).
class QtAnimationEditorDialog final : public QDialog {
  public:
    QtAnimationEditorDialog(QWidget* parent,
                            AssetManager assets,
                            std::string path,
                            World* scene = nullptr,
                            Entity owner = {})
        : QDialog(parent), assets_(std::move(assets)), path_(std::move(path)), scene_(scene),
          owner_(owner) {
        setWindowTitle("Animation clip — " + QString::fromStdString(path_));
        resize(1320, 760);
        auto* layout = new QVBoxLayout(this);
        // The editing column on the left, the 3D preview on the right.
        auto* columns = new QSplitter(Qt::Horizontal);
        columns->setChildrenCollapsible(false);
        auto* editorColumn = new QWidget;
        auto* editor = new QVBoxLayout(editorColumn);
        editor->setContentsMargins(0, 0, 0, 0);
        columns->addWidget(editorColumn);
        preview_ = new QtAnimationPreview(this, assets_);
        preview_->clip = [this]() -> const AnimationClip& { return clip_; };
        columns->addWidget(preview_);
        columns->setStretchFactor(0, 1);
        columns->setStretchFactor(1, 0);
        columns->setSizes({640, 420});
        layout->addWidget(columns, 1);
        auto* form = new QFormLayout;
        duration_ = new QDoubleSpinBox;
        duration_->setRange(.01, 3600);
        duration_->setDecimals(3);
        duration_->setSingleStep(.1);
        form->addRow("Duration (s)", duration_);
        model_ = new QLabel;
        model_->setTextFormat(Qt::PlainText);
        form->addRow("Source model", model_);
        editor->addLayout(form);
        // Transport and timeline: the dope sheet/curve canvas edits keys in time.
        timeline_ = new QtAnimationTimeline;
        timeline_->clip = [this]() -> const AnimationClip& { return clip_; };
        auto* transport = new QHBoxLayout;
        auto* play = new QPushButton("Play");
        auto* loop = new QCheckBox("Loop");
        auto* curves = new QCheckBox("Curves");
        auto* fit = new QPushButton("Fit");
        time_ = new QLabel("0.000 s");
        sample_ = new QLabel;
        sample_->setTextFormat(Qt::PlainText);
        transport->addWidget(play);
        transport->addWidget(loop);
        transport->addWidget(curves);
        transport->addWidget(fit);
        transport->addSpacing(12);
        transport->addWidget(time_);
        transport->addSpacing(12);
        transport->addWidget(sample_, 1);
        editor->addLayout(transport);
        editor->addWidget(timeline_, 2);
        connect(play, &QPushButton::clicked, this, [this] {
            timeline_->setPlaying(!timeline_->playing());
        });
        connect(
            loop, &QCheckBox::toggled, this, [this](bool enabled) { timeline_->loop = enabled; });
        connect(curves, &QCheckBox::toggled, this, [this](bool enabled) {
            timeline_->curves = enabled;
            timeline_->update();
        });
        connect(fit, &QPushButton::clicked, this, [this] { timeline_->fit(); });
        timeline_->playingChanged = [play](bool playing) {
            play->setText(playing ? "Pause" : "Play");
        };
        timeline_->playheadChanged = [this](float) { refreshSample(); };
        timeline_->trackSelected = [this](int track) {
            if (track >= 0 && track < int(clip_.tracks.size())) {
                tracks_->selectRow(track);
            }
        };
        timeline_->keySelected = [this](int track, int key) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            if (track != selected_) {
                tracks_->selectRow(track);
            }
            if (key >= 0 && track == selected_ &&
                key < int(clip_.tracks[size_t(track)].keys.size())) {
                keys_->selectRow(key);
            }
        };
        timeline_->keyMoved = [this](int track, int key, float time) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            auto& keys = clip_.tracks[size_t(track)].keys;
            if (key < 0 || key >= int(keys.size())) {
                return;
            }
            keys[size_t(key)].time = time;
            if (track == selected_) {
                const QSignalBlocker blocker(keys_);
                if (auto* item = keys_->item(key, 0)) {
                    item->setText(QString::number(time));
                }
            }
            refreshPreview();
            status_->setText("Unsaved clip changes.");
        };
        timeline_->keyMoveFinished = [this](int track, int key) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            auto& keys = clip_.tracks[size_t(track)].keys;
            if (key < 0 || key >= int(keys.size())) {
                return;
            }
            // Keys must stay sorted for sampling; the dragged key keeps its time.
            const float time = keys[size_t(key)].time;
            sortKeys(keys);
            int index = int(keys.size()) - 1;
            while (index > 0 && keys[size_t(index)].time != time) {
                --index;
            }
            if (track == selected_) {
                refreshKeys();
                keys_->selectRow(index);
            }
            timeline_->selectKey(track, index);
        };
        timeline_->keyCreated = [this](int track, float time) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            auto& item = clip_.tracks[size_t(track)];
            AnimationKey key;
            key.time = time;
            key.value = sampleAnimationTrack(item, time); // Keeps the curve unchanged.
            item.keys.push_back(key);
            sortKeys(item.keys);
            int index = int(item.keys.size()) - 1;
            while (index > 0 && item.keys[size_t(index)].time != time) {
                --index;
            }
            if (track != selected_) {
                tracks_->selectRow(track);
            }
            refreshKeys();
            keys_->selectRow(index);
            timeline_->selectKey(track, index);
            status_->setText("Unsaved clip changes.");
        };
        timeline_->keyDeleted = [this](int track, int key) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            auto& keys = clip_.tracks[size_t(track)].keys;
            if (key < 0 || key >= int(keys.size())) {
                return;
            }
            keys.erase(keys.begin() + key);
            if (track != selected_) {
                tracks_->selectRow(track);
            }
            timeline_->selectKey(track, -1);
            refreshKeys();
            status_->setText("Unsaved clip changes.");
        };
        auto* splitter = new QSplitter(Qt::Horizontal);
        tracks_ = new QTableWidget(0, 3);
        tracks_->setHorizontalHeaderLabels({"Target", "Property", "Keys"});
        tracks_->horizontalHeader()->setStretchLastSection(true);
        tracks_->verticalHeader()->setVisible(false);
        keys_ = new QTableWidget(0, 2);
        keys_->setHorizontalHeaderLabels({"Time (s)", "Value"});
        keys_->horizontalHeader()->setStretchLastSection(true);
        keys_->verticalHeader()->setVisible(false);
        splitter->addWidget(tracks_);
        splitter->addWidget(keys_);
        splitter->setSizes({380, 420});
        editor->addWidget(splitter, 1);
        auto* trackButtons = new QHBoxLayout;
        auto* addTrack = new QPushButton("Add track");
        auto* removeTrack = new QPushButton("Remove track");
        trackButtons->addWidget(addTrack);
        trackButtons->addWidget(removeTrack);
        trackButtons->addStretch();
        editor->addLayout(trackButtons);
        auto* keyButtons = new QHBoxLayout;
        auto* addKey = new QPushButton("Add key");
        auto* removeKey = new QPushButton("Remove key");
        auto* sortKeys = new QPushButton("Sort by time");
        keyButtons->addWidget(addKey);
        keyButtons->addWidget(removeKey);
        keyButtons->addWidget(sortKeys);
        keyButtons->addStretch();
        editor->addLayout(keyButtons);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QHBoxLayout;
        auto* save = new QPushButton("Save");
        auto* reload = new QPushButton("Reload");
        auto* close = new QPushButton("Close");
        buttons->addWidget(save);
        buttons->addWidget(reload);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(save, &QPushButton::clicked, this, [this] { saveClip(); });
        connect(reload, &QPushButton::clicked, this, [this] { load(); });
        connect(addTrack, &QPushButton::clicked, this, [this] {
            AnimationTrack track;
            track.target = "";
            track.property = "Transform.position";
            clip_.tracks.push_back(track);
            refreshTracks();
            tracks_->selectRow(int(clip_.tracks.size()) - 1);
            selectTrack(int(clip_.tracks.size()) - 1);
        });
        connect(removeTrack, &QPushButton::clicked, this, [this] {
            const int row = tracks_->currentRow();
            if (row < 0 || row >= int(clip_.tracks.size())) {
                return;
            }
            clip_.tracks.erase(clip_.tracks.begin() + row);
            refreshTracks();
            if (!clip_.tracks.empty()) {
                tracks_->selectRow(std::min(row, int(clip_.tracks.size()) - 1));
                selectTrack(std::min(row, int(clip_.tracks.size()) - 1));
            } else {
                keys_->setRowCount(0);
            }
        });
        connect(addKey, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            if (!track) {
                status_->setText("Select a track first.");
                return;
            }
            AnimationKey key;
            key.time = track->keys.empty() ? 0 : track->keys.back().time + .25f;
            track->keys.push_back(key);
            refreshKeys();
            keys_->selectRow(int(track->keys.size()) - 1);
        });
        connect(removeKey, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            const int row = keys_->currentRow();
            if (!track || row < 0 || row >= int(track->keys.size())) {
                return;
            }
            track->keys.erase(track->keys.begin() + row);
            refreshKeys();
        });
        connect(sortKeys, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            if (!track) {
                return;
            }
            std::stable_sort(
                track->keys.begin(),
                track->keys.end(),
                [](const AnimationKey& a, const AnimationKey& b) { return a.time < b.time; });
            refreshKeys();
        });
        connect(duration_, &QDoubleSpinBox::valueChanged, this, [this](double value) {
            clip_.duration = float(value);
            timeline_->setPlayhead(timeline_->playhead()); // Clamps to the new duration.
        });
        connect(tracks_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
            if (row >= 0) {
                selectTrack(row);
            }
        });
        connect(tracks_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            const int row = item->row();
            if (row < 0 || row >= int(clip_.tracks.size()) || item->column() != 0) {
                return;
            }
            clip_.tracks[size_t(row)].target = item->text().toStdString();
            refreshPreview();
            status_->setText("Unsaved clip changes.");
        });
        connect(keys_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
            timeline_->selectKey(selected_, row);
        });
        connect(keys_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            AnimationTrack* track = selectedTrack();
            if (!track) {
                return;
            }
            const int row = item->row();
            if (row < 0 || row >= int(track->keys.size())) {
                return;
            }
            auto& key = track->keys[size_t(row)];
            if (item->column() == 0) {
                key.time = float(item->text().toDouble());
            } else {
                parseValue(*track, key, item->text());
            }
            refreshPreview();
            status_->setText("Unsaved clip changes.");
        });
        load();
    }

  private:
    AssetManager assets_;
    std::string path_;
    World* scene_ = nullptr;
    Entity owner_{};
    AnimationClip clip_;
    QtAnimationPreview* preview_ = nullptr;
    void refreshPreview() {
        preview_->sample(timeline_->playhead());
    }
    QtAnimationTimeline* timeline_ = nullptr;
    QDoubleSpinBox* duration_ = nullptr;
    QLabel *model_ = nullptr, *status_ = nullptr, *time_ = nullptr, *sample_ = nullptr;
    QTableWidget *tracks_ = nullptr, *keys_ = nullptr;
    int selected_ = -1;
    AnimationTrack* selectedTrack() {
        if (selected_ < 0 || selected_ >= int(clip_.tracks.size())) {
            return nullptr;
        }
        return &clip_.tracks[size_t(selected_)];
    }
    static QString valueText(const AnimationTrack& track, const AnimationKey& key) {
        const auto* property = animationProperty(track.property);
        const int lanes = property ? property->lanes() : 1;
        QStringList parts;
        for (int i = 0; i < lanes; ++i) {
            parts << QString::number(key.value[size_t(i)]);
        }
        return parts.join(", ");
    }
    static void sortKeys(ModelOwnedArray<AnimationKey>& keys) {
        std::stable_sort(
            keys.begin(), keys.end(), [](const AnimationKey& a, const AnimationKey& b) {
                return a.time < b.time;
            });
    }
    void refreshSample() {
        time_->setText(QString("%1 s").arg(timeline_->playhead(), 0, 'f', 3));
        refreshPreview();
        const auto* track = selectedTrack();
        sample_->setText(
            track && !track->keys.empty()
                ? "Value at playhead: " +
                      valueText(*track,
                                AnimationKey{timeline_->playhead(),
                                             sampleAnimationTrack(*track, timeline_->playhead())})
                : QString());
    }
    static void parseValue(const AnimationTrack& track, AnimationKey& key, const QString& text) {
        const auto* property = animationProperty(track.property);
        const int lanes = property ? property->lanes() : 1;
        const auto parts = text.split(',', Qt::SkipEmptyParts);
        for (int i = 0; i < lanes && i < parts.size(); ++i) {
            key.value[size_t(i)] = float(parts[i].trimmed().toDouble());
        }
    }
    void load() {
        try {
            clip_ = loadAnimationClip(assets_, path_);
            const QSignalBlocker blocker(duration_);
            duration_->setValue(clip_.duration);
            model_->setText(clip_.model.empty() ? "(no model — transform clip)"
                                                : QString::fromStdString(clip_.model) + " #" +
                                                      QString::number(clip_.modelAnimation));
            selected_ = clip_.tracks.empty() ? -1 : 0;
            preview_->rebuild(scene_, owner_);
            refreshTracks();
            timeline_->selectKey(selected_, -1);
            refreshSample();
            status_->setText("Editing " + QString::fromStdString(path_));
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void saveClip() {
        try {
            saveAnimationClip(assets_, path_, clip_);
            status_->setText("Saved " + QString::fromStdString(path_));
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void refreshTracks() {
        const QSignalBlocker blocker(tracks_);
        tracks_->setRowCount(int(clip_.tracks.size()));
        for (int row = 0; row < int(clip_.tracks.size()); ++row) {
            const auto& track = clip_.tracks[size_t(row)];
            auto* target = new QTableWidgetItem(QString::fromStdString(track.target));
            target->setFlags(Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            tracks_->setItem(row, 0, target);
            auto* property = new QComboBox;
            for (const auto& candidate : animationProperties) {
                property->addItem(QString::fromUtf8(candidate.name));
            }
            property->setCurrentText(QString::fromStdString(track.property));
            connect(
                property, &QComboBox::currentTextChanged, this, [this, row](const QString& text) {
                    if (row >= int(clip_.tracks.size())) {
                        return;
                    }
                    clip_.tracks[size_t(row)].property = text.toStdString();
                    refreshKeys();
                    status_->setText("Unsaved clip changes.");
                });
            tracks_->setCellWidget(row, 1, property);
            auto* count = new QTableWidgetItem(QString::number(track.keys.size()));
            count->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            tracks_->setItem(row, 2, count);
        }
        if (selected_ >= int(clip_.tracks.size())) {
            selected_ = int(clip_.tracks.size()) - 1;
        }
        if (selected_ >= 0) {
            tracks_->selectRow(selected_);
        }
        refreshKeys();
        timeline_->update();
        refreshPreview();
    }
    void selectTrack(int row) {
        if (row < 0 || row >= int(clip_.tracks.size())) {
            return;
        }
        selected_ = row;
        timeline_->selectKey(row, -1);
        refreshKeys();
        refreshSample();
    }
    void refreshKeys() {
        // The table is rebuilt, so a key selected on the timeline is dropped.
        timeline_->selectKey(selected_, -1);
        const QSignalBlocker blocker(keys_);
        const auto* track = selectedTrack();
        if (!track) {
            keys_->setRowCount(0);
            return;
        }
        keys_->setRowCount(int(track->keys.size()));
        for (int row = 0; row < int(track->keys.size()); ++row) {
            const auto& key = track->keys[size_t(row)];
            auto* time = new QTableWidgetItem(QString::number(key.time));
            time->setFlags(Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            keys_->setItem(row, 0, time);
            auto* value = new QTableWidgetItem(valueText(*track, key));
            value->setFlags(Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            keys_->setItem(row, 1, value);
        }
        refreshPreview();
    }
};
