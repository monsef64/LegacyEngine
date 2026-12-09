#pragma once
#include "animation/animation_clip.hpp"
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
// interchangeable with the legacy editor.
class QtAnimationEditorDialog final : public QDialog {
  public:
    QtAnimationEditorDialog(QWidget* parent, AssetManager assets, std::string path)
        : QDialog(parent), assets_(std::move(assets)), path_(std::move(path)) {
        setWindowTitle("Animation clip — " + QString::fromStdString(path_));
        resize(860, 600);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        duration_ = new QDoubleSpinBox;
        duration_->setRange(.01, 3600);
        duration_->setDecimals(3);
        duration_->setSingleStep(.1);
        form->addRow("Duration (s)", duration_);
        model_ = new QLabel;
        model_->setTextFormat(Qt::PlainText);
        form->addRow("Source model", model_);
        layout->addLayout(form);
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
        layout->addWidget(splitter, 1);
        auto* trackButtons = new QHBoxLayout;
        auto* addTrack = new QPushButton("Add track");
        auto* removeTrack = new QPushButton("Remove track");
        trackButtons->addWidget(addTrack);
        trackButtons->addWidget(removeTrack);
        trackButtons->addStretch();
        layout->addLayout(trackButtons);
        auto* keyButtons = new QHBoxLayout;
        auto* addKey = new QPushButton("Add key");
        auto* removeKey = new QPushButton("Remove key");
        auto* sortKeys = new QPushButton("Sort by time");
        keyButtons->addWidget(addKey);
        keyButtons->addWidget(removeKey);
        keyButtons->addWidget(sortKeys);
        keyButtons->addStretch();
        layout->addLayout(keyButtons);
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
            status_->setText("Unsaved clip changes.");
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
            status_->setText("Unsaved clip changes.");
        });
        load();
    }

  private:
    AssetManager assets_;
    std::string path_;
    AnimationClip clip_;
    QDoubleSpinBox* duration_ = nullptr;
    QLabel *model_ = nullptr, *status_ = nullptr;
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
            refreshTracks();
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
    }
    void selectTrack(int row) {
        if (row < 0 || row >= int(clip_.tracks.size())) {
            return;
        }
        selected_ = row;
        refreshKeys();
    }
    void refreshKeys() {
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
    }
};
