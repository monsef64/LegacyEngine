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
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// Native animation clip editor. Clips are project .leanim assets: this dialog
// edits the duration, the tracks (target object + animated property) and each
// track's keys, then saves through the engine's own encoder so the file stays
// interchangeable with the legacy editor. `scene`/`owner` is the object selected
// in the scene when the clip was opened: transform clips are previewed on a copy
// of it (clips referencing a model are previewed on the model).
class QtAnimationEditorDialog final : public QDialog {
  public:
    using SceneEditingAllowed = std::function<bool()>;
    using AssignClip = std::function<bool(Entity, const std::string&, bool)>;

    QtAnimationEditorDialog(QWidget* parent,
                            AssetManager assets,
                            std::string path,
                            World* scene = nullptr,
                            Entity owner = {},
                            SceneEditingAllowed sceneEditingAllowed = {},
                            AssignClip assignClip = {})
        : QDialog(parent), assets_(std::move(assets)), path_(std::move(path)), scene_(scene),
          owner_(owner), sceneEditingAllowed_(std::move(sceneEditingAllowed)),
          assignClip_(std::move(assignClip)) {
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
        duration_->setRange(.001, 86400);
        duration_->setDecimals(3);
        duration_->setSingleStep(.1);
        duration_->setKeyboardTracking(false);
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
        timeline_->trackSelected = [this](int track) { selectTimelineTrack(track); };
        timeline_->keySelected = [this](int track, int key) {
            if (track < 0 || track >= int(clip_.tracks.size())) {
                return;
            }
            if (track != selected_) {
                selectTimelineTrack(track);
            }
            if (track != selected_) {
                return;
            }
            if (key >= 0 && key < int(clip_.tracks[size_t(track)].keys.size())) {
                keys_->selectRow(key);
            } else {
                const QSignalBlocker blocker(keys_);
                keys_->setCurrentCell(-1, -1);
                keys_->clearSelection();
                updateActionStates();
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
            sortAnimationKeys(keys);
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
            std::size_t total = 0;
            for (const auto& candidate : clip_.tracks) {
                total += candidate.keys.size();
            }
            if (item.keys.size() >= 4096 || total >= 16384) {
                status_->setText("Animation key limit reached (4096 per track, 16384 per clip).");
                return;
            }
            AnimationKey key;
            key.time = time;
            key.value = sampleAnimationTrack(item, time); // Keeps the curve unchanged.
            item.keys.push_back(key);
            sortAnimationKeys(item.keys);
            int index = int(item.keys.size()) - 1;
            while (index > 0 && item.keys[size_t(index)].time != time) {
                --index;
            }
            if (track != selected_) {
                selectTimelineTrack(track);
            }
            refreshTracks();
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
                selectTimelineTrack(track);
            }
            timeline_->selectKey(track, -1);
            refreshTracks();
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
        captureKey_ = new QPushButton("Capture key from Level");
        keyButtons->addWidget(addKey);
        keyButtons->addWidget(removeKey);
        keyButtons->addWidget(sortKeys);
        keyButtons->addWidget(captureKey_);
        keyButtons->addStretch();
        editor->addLayout(keyButtons);
        auto* clipboardButtons = new QHBoxLayout;
        copyKey_ = new QPushButton("Copy key");
        copyTrack_ = new QPushButton("Copy track keys");
        pasteKeys_ = new QPushButton("Paste at playhead");
        clipboardButtons->addWidget(copyKey_);
        clipboardButtons->addWidget(copyTrack_);
        clipboardButtons->addWidget(pasteKeys_);
        clipboardButtons->addStretch();
        editor->addLayout(clipboardButtons);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QHBoxLayout;
        auto* save = new QPushButton("Save");
        auto* reload = new QPushButton("Reload");
        assignScene_ = new QPushButton("Assign to level selection");
        auto* close = new QPushButton("Close");
        assignScene_->setVisible(bool(assignClip_));
        buttons->addWidget(save);
        buttons->addWidget(reload);
        buttons->addWidget(assignScene_);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(save, &QPushButton::clicked, this, [this] { saveClip(); });
        connect(reload, &QPushButton::clicked, this, [this] { load(); });
        connect(captureKey_, &QPushButton::clicked, this, [this] { captureKeyFromScene(); });
        connect(copyKey_, &QPushButton::clicked, this, [this] { copyKeys(false); });
        connect(copyTrack_, &QPushButton::clicked, this, [this] { copyKeys(true); });
        connect(pasteKeys_, &QPushButton::clicked, this, [this] { pasteCopiedKeys(); });
        connect(assignScene_, &QPushButton::clicked, this, [this] { assignToSceneSelection(); });
        auto* copyShortcut = new QShortcut(QKeySequence::Copy, timeline_);
        copyShortcut->setContext(Qt::WidgetShortcut);
        connect(copyShortcut, &QShortcut::activated, this, [this] { copyKeys(false); });
        auto* pasteShortcut = new QShortcut(QKeySequence::Paste, timeline_);
        pasteShortcut->setContext(Qt::WidgetShortcut);
        connect(pasteShortcut, &QShortcut::activated, this, [this] { pasteCopiedKeys(); });
        connect(addTrack, &QPushButton::clicked, this, [this] {
            if (clip_.tracks.size() >= 64) {
                status_->setText("Track limit reached (64 per clip).");
                return;
            }
            AnimationTrack track;
            track.property = "Transform.position";
            clip_.tracks.push_back(track);
            refreshTracks();
            const int row = int(clip_.tracks.size()) - 1;
            tracks_->selectRow(row);
            selectTrack(row);
            status_->setText("Unsaved clip changes.");
        });
        connect(removeTrack, &QPushButton::clicked, this, [this] {
            const int row = tracks_->currentRow();
            if (row < 0 || row >= int(clip_.tracks.size())) {
                return;
            }
            clip_.tracks.erase(clip_.tracks.begin() + row);
            selected_ = clip_.tracks.empty() ? -1 : std::min(row, int(clip_.tracks.size()) - 1);
            refreshTracks();
            if (selected_ >= 0) {
                tracks_->selectRow(selected_);
                selectTrack(selected_);
            } else {
                keys_->setRowCount(0);
                updateActionStates();
            }
            status_->setText("Unsaved clip changes.");
        });
        connect(addKey, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            if (!track) {
                status_->setText("Select a track first.");
                return;
            }
            std::size_t total = 0;
            for (const auto& item : clip_.tracks) {
                total += item.keys.size();
            }
            if (track->keys.size() >= 4096 || total >= 16384) {
                status_->setText("Animation key limit reached (4096 per track, 16384 per clip).");
                return;
            }
            AnimationKey key;
            key.time = track->keys.empty() ? 0 : track->keys.back().time + .25f;
            if (!std::isfinite(key.time) || key.time > clip_.duration) {
                status_->setText("No room for another key after the last key; extend the clip first.");
                return;
            }
            track->keys.push_back(key);
            refreshTracks();
            keys_->selectRow(int(track->keys.size()) - 1);
            timeline_->selectKey(selected_, int(track->keys.size()) - 1);
            status_->setText("Unsaved clip changes.");
        });
        connect(removeKey, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            const int row = keys_->currentRow();
            if (!track || row < 0 || row >= int(track->keys.size())) {
                return;
            }
            track->keys.erase(track->keys.begin() + row);
            refreshTracks();
            status_->setText("Unsaved clip changes.");
        });
        connect(sortKeys, &QPushButton::clicked, this, [this] {
            AnimationTrack* track = selectedTrack();
            if (!track) {
                return;
            }
            sortAnimationKeys(track->keys);
            refreshKeys();
            status_->setText("Unsaved clip changes.");
        });
        connect(duration_, &QDoubleSpinBox::valueChanged, this, [this](double value) {
            if (!clip_.model.empty()) {
                return;
            }
            double minimum = .001;
            for (const auto& track : clip_.tracks) {
                if (!track.keys.empty()) {
                    minimum = std::max(minimum, double(track.keys.back().time));
                }
            }
            if (value < minimum) {
                const QSignalBlocker blocker(duration_);
                duration_->setValue(minimum);
                value = minimum;
            }
            clip_.duration = float(value);
            timeline_->setPlayhead(timeline_->playhead()); // Clamps to the new duration.
            status_->setText("Unsaved clip changes.");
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
            updateActionStates();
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
                bool ok = false;
                const double parsed = item->text().toDouble(&ok);
                if (!ok || !std::isfinite(parsed)) {
                    const QSignalBlocker blocker(keys_);
                    item->setText(QString::number(key.time));
                    status_->setText("Key time must be a finite number.");
                    return;
                }
                const float low = row > 0 ? track->keys[size_t(row - 1)].time + .0001f : 0.f;
                const float high = row + 1 < int(track->keys.size())
                                       ? track->keys[size_t(row + 1)].time - .0001f
                                       : clip_.duration;
                if (low > high) {
                    const QSignalBlocker blocker(keys_);
                    item->setText(QString::number(key.time));
                    status_->setText("There is no valid time between the neighbouring keys.");
                    return;
                }
                key.time = std::clamp(float(parsed), low, high);
                const QSignalBlocker blocker(keys_);
                item->setText(QString::number(key.time));
            } else {
                if (!parseValue(*track, key, item->text())) {
                    const QSignalBlocker blocker(keys_);
                    item->setText(valueText(*track, key));
                    status_->setText("Key values must be finite numbers in the property's range.");
                    return;
                }
            }
            refreshPreview();
            refreshSample();
            timeline_->update();
            status_->setText("Unsaved clip changes.");
        });
        load();
    }

  private:
    AssetManager assets_;
    std::string path_;
    World* scene_ = nullptr;
    Entity owner_{};
    SceneEditingAllowed sceneEditingAllowed_;
    AssignClip assignClip_;
    AnimationClip clip_;
    bool clipLoaded_ = false;
    QtAnimationPreview* preview_ = nullptr;
    QtAnimationTimeline* timeline_ = nullptr;
    void refreshPreview() {
        preview_->sample(timeline_->playhead());
    }
    QDoubleSpinBox* duration_ = nullptr;
    QLabel *model_ = nullptr, *status_ = nullptr, *time_ = nullptr, *sample_ = nullptr;
    QTableWidget *tracks_ = nullptr, *keys_ = nullptr;
    QPushButton *captureKey_ = nullptr, *copyKey_ = nullptr, *copyTrack_ = nullptr,
                *pasteKeys_ = nullptr, *assignScene_ = nullptr;
    int selected_ = -1;
    inline static std::vector<AnimationKey> copiedKeys_;
    inline static std::string copiedProperty_;
    AnimationTrack* selectedTrack() {
        if (selected_ < 0 || selected_ >= int(clip_.tracks.size())) {
            return nullptr;
        }
        return &clip_.tracks[size_t(selected_)];
    }
    bool sceneEditingAllowed() const {
        return !sceneEditingAllowed_ || sceneEditingAllowed_();
    }
    void updateActionStates() {
        auto* track = selectedTrack();
        const int key = keys_ ? keys_->currentRow() : -1;
        const bool hasOwner = scene_ && scene_->alive(owner_);
        if (captureKey_) {
            captureKey_->setEnabled(clipLoaded_ && track && hasOwner && sceneEditingAllowed() &&
                                    animationProperty(track->property));
        }
        if (copyKey_) {
            copyKey_->setEnabled(clipLoaded_ && track && key >= 0 &&
                                 key < int(track->keys.size()));
        }
        if (copyTrack_) {
            copyTrack_->setEnabled(clipLoaded_ && track && !track->keys.empty());
        }
        if (pasteKeys_) {
            pasteKeys_->setEnabled(clipLoaded_ && track && !copiedKeys_.empty() &&
                                   track->property == copiedProperty_);
        }
        if (assignScene_) {
            assignScene_->setEnabled(clipLoaded_ && bool(assignClip_) && hasOwner &&
                                     sceneEditingAllowed());
        }
    }
    void copyKeys(bool wholeTrack) {
        auto* track = selectedTrack();
        const int row = keys_ ? keys_->currentRow() : -1;
        if (!track || track->keys.empty() ||
            (!wholeTrack && (row < 0 || row >= int(track->keys.size())))) {
            status_->setText(wholeTrack ? "Select a track with keys first."
                                        : "Select a key first.");
            return;
        }
        copiedKeys_.clear();
        if (wholeTrack) {
            copiedKeys_.assign(track->keys.begin(), track->keys.end());
        } else {
            copiedKeys_.push_back(track->keys[size_t(row)]);
        }
        std::stable_sort(copiedKeys_.begin(), copiedKeys_.end(), [](const auto& a, const auto& b) {
            return a.time < b.time;
        });
        const float origin = copiedKeys_.front().time;
        if (!std::isfinite(origin)) {
            copiedKeys_.clear();
            copiedProperty_.clear();
            status_->setText("Cannot copy keys with non-finite times.");
            updateActionStates();
            return;
        }
        for (auto& key : copiedKeys_) {
            if (!std::isfinite(key.time)) {
                copiedKeys_.clear();
                copiedProperty_.clear();
                status_->setText("Cannot copy keys with non-finite times.");
                updateActionStates();
                return;
            }
            key.time -= origin;
        }
        copiedProperty_ = track->property;
        status_->setText(QString("Copied %1 key%2 (%3); paste on a matching property track.")
                             .arg(qulonglong(copiedKeys_.size()))
                             .arg(copiedKeys_.size() == 1 ? QString{} : QStringLiteral("s"))
                             .arg(QString::fromStdString(copiedProperty_)));
        updateActionStates();
    }
    void pasteCopiedKeys() {
        auto* track = selectedTrack();
        if (!track || copiedKeys_.empty() || track->property != copiedProperty_) {
            status_->setText("Select a destination track with the same property as the copied keys.");
            return;
        }
        const float start = std::clamp(timeline_->playhead(), 0.f, clip_.duration);
        const float relativeEnd = copiedKeys_.back().time;
        const float end = start + relativeEnd;
        if (!std::isfinite(relativeEnd) || relativeEnd < 0 || !std::isfinite(end) || end > 86400) {
            status_->setText("Pasted keys would exceed the 86400-second clip limit.");
            return;
        }
        auto staged = track->keys;
        sortAnimationKeys(staged);
        for (const auto& copied : copiedKeys_) {
            if (!std::isfinite(copied.time) || copied.time < 0) {
                status_->setText("Copied key times are invalid.");
                return;
            }
            AnimationKey key = copied;
            key.time += start;
            auto at = std::lower_bound(
                staged.begin(), staged.end(), key.time, [](const auto& existing, float time) {
                    return existing.time < time;
                });
            if (at != staged.end() && std::abs(at->time - key.time) < .00001f) {
                *at = key;
            } else if (at != staged.begin() && std::abs((at - 1)->time - key.time) < .00001f) {
                *(at - 1) = key;
            } else {
                staged.insert(at, key);
            }
        }
        std::size_t total = staged.size();
        for (int i = 0; i < int(clip_.tracks.size()); ++i) {
            if (i != selected_) {
                total += clip_.tracks[size_t(i)].keys.size();
            }
        }
        if (staged.size() > 4096 || total > 16384) {
            status_->setText("Paste exceeds the animation key limit (4096 per track, 16384 per clip).");
            return;
        }
        track->keys = std::move(staged);
        clip_.duration = std::max(clip_.duration, end);
        {
            const QSignalBlocker blocker(duration_);
            duration_->setValue(clip_.duration);
        }
        timeline_->setPlaying(false);
        timeline_->setPlayhead(start);
        const int pastedTrack = selected_;
        refreshTracks();
        tracks_->selectRow(pastedTrack);
        int pastedKey = 0;
        while (pastedKey < int(track->keys.size()) &&
               std::abs(track->keys[size_t(pastedKey)].time - start) >= .00001f) {
            ++pastedKey;
        }
        if (pastedKey < int(track->keys.size())) {
            keys_->selectRow(pastedKey);
            timeline_->selectKey(pastedTrack, pastedKey);
        }
        status_->setText(QString("Pasted %1 key%2 at %3 s. Unsaved clip changes.")
                             .arg(qulonglong(copiedKeys_.size()))
                             .arg(copiedKeys_.size() == 1 ? QString{} : QStringLiteral("s"))
                             .arg(start, 0, 'f', 3));
        updateActionStates();
    }
    void captureKeyFromScene() {
        auto* track = selectedTrack();
        if (!track || !scene_ || !scene_->alive(owner_)) {
            status_->setText("Open the clip with a level object selected to capture its current pose.");
            return;
        }
        if (!sceneEditingAllowed()) {
            status_->setText("Stop Play before capturing a key from the level.");
            return;
        }
        const auto* property = animationProperty(track->property);
        if (!property) {
            status_->setText("The selected track has an unsupported property.");
            return;
        }
        const auto target = animationTarget(*scene_, owner_, track->target);
        if (!scene_->alive(target)) {
            status_->setText("The track target does not exist under the opened level object.");
            return;
        }
        AnimationValue value{};
        // An absent ObjectActivity means enabled. Read that default without adding
        // a component as a side effect of capturing a key.
        if (std::string_view(property->name) == "GameObject.enabled" &&
            !scene_->has<ObjectActivity>(target)) {
            value[0] = 1.f;
        } else if (!readAnimationValue(*scene_, target, *property, value)) {
            status_->setText("The target does not have the component for this property.");
            return;
        }
        for (int lane = 0; lane < property->lanes(); ++lane) {
            const float component = value[size_t(lane)];
            if (!std::isfinite(component)) {
                status_->setText("The selected level value is not finite and cannot be keyed.");
                return;
            }
            if (component < property->minimum || component > property->maximum) {
                status_->setText("The selected level value is outside this property's animation range.");
                return;
            }
        }
        const float time = timeline_->playhead();
        if (!std::isfinite(time) || time < 0 || time > clip_.duration) {
            status_->setText("The playhead is outside the clip duration.");
            return;
        }
        sortAnimationKeys(track->keys);
        auto key = std::lower_bound(track->keys.begin(),
                                    track->keys.end(),
                                    time,
                                    [](const auto& existing, float t) { return existing.time < t; });
        constexpr float sameTimeTolerance = .00001f;
        auto matching = key;
        if (matching == track->keys.end() ||
            std::abs(matching->time - time) >= sameTimeTolerance) {
            if (matching != track->keys.begin() &&
                std::abs((matching - 1)->time - time) < sameTimeTolerance) {
                --matching;
            } else {
                matching = track->keys.end();
            }
        }
        int index = 0;
        if (matching != track->keys.end()) {
            matching->value = value;
            index = int(matching - track->keys.begin());
        } else {
            std::size_t total = 0;
            for (const auto& candidate : clip_.tracks) {
                total += candidate.keys.size();
            }
            if (track->keys.size() >= 4096 || total >= 16384) {
                status_->setText("Animation key limit reached (4096 per track, 16384 per clip).");
                return;
            }
            key = track->keys.insert(key, AnimationKey{time, value});
            index = int(key - track->keys.begin());
        }
        refreshTracks();
        tracks_->selectRow(selected_);
        keys_->selectRow(index);
        timeline_->selectKey(selected_, index);
        status_->setText("Captured the opened level object's current value. Unsaved clip changes.");
    }
    void assignToSceneSelection() {
        if (!assignClip_ || !scene_ || !scene_->alive(owner_)) {
            status_->setText("Open the clip with a level object selected to assign it.");
            return;
        }
        if (!sceneEditingAllowed()) {
            status_->setText("Stop Play before assigning a clip to the level.");
            return;
        }
        if (assignClip_(owner_, path_, timeline_->loop)) {
            status_->setText("Assigned the clip to the level selection.");
        } else {
            status_->setText("Assignment was not applied; see the editor Console.");
        }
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
    static void sortAnimationKeys(ModelOwnedArray<AnimationKey>& keys) {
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
    static bool parseValue(const AnimationTrack& track, AnimationKey& key, const QString& text) {
        const auto* property = animationProperty(track.property);
        if (!property) {
            return false;
        }
        const int lanes = property->lanes();
        const auto parts = text.split(',', Qt::SkipEmptyParts);
        if (parts.size() != lanes) {
            return false;
        }
        auto value = key.value;
        for (int i = 0; i < lanes; ++i) {
            bool ok = false;
            const double parsed = parts[i].trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(parsed)) {
                return false;
            }
            float lane = std::clamp(float(parsed), property->minimum, property->maximum);
            if (property->kind == AnimationValueKind::Boolean) {
                lane = lane >= .5f ? 1.f : 0.f;
            }
            value[size_t(i)] = lane;
        }
        key.value = value;
        return true;
    }
    void load() {
        clipLoaded_ = false;
        try {
            clip_ = loadAnimationClip(assets_, path_);
            clipLoaded_ = true;
            duration_->setEnabled(clip_.model.empty());
            const QSignalBlocker blocker(duration_);
            duration_->setValue(clip_.duration);
            model_->setText(clip_.model.empty() ? "(no model — transform clip)"
                                                : QString::fromStdString(clip_.model) + " #" +
                                                      QString::number(clip_.modelAnimation));
            selected_ = clip_.tracks.empty() ? -1 : 0;
            timeline_->setPlaying(false);
            timeline_->setPlayhead(0);
            preview_->rebuild(scene_, owner_);
            refreshTracks();
            timeline_->selectKey(selected_, -1);
            refreshSample();
            status_->setText("Editing " + QString::fromStdString(path_));
            updateActionStates();
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
            updateActionStates();
        }
    }
    void saveClip() {
        try {
            if (!clipLoaded_) {
                throw std::runtime_error("The animation clip did not load successfully");
            }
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
        updateActionStates();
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
    void selectTimelineTrack(int row) {
        if (row < 0 || row >= int(clip_.tracks.size())) {
            return;
        }
        if (row != selected_) {
            const QSignalBlocker blocker(tracks_);
            tracks_->selectRow(row);
        }
        selectTrack(row);
    }
    void refreshKeys() {
        // The table is rebuilt, so a key selected on the timeline is dropped.
        timeline_->selectKey(selected_, -1);
        const QSignalBlocker blocker(keys_);
        const auto* track = selectedTrack();
        if (!track) {
            keys_->setRowCount(0);
            updateActionStates();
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
        updateActionStates();
    }
};
