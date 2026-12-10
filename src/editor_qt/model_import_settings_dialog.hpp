#pragma once
#include "models/model_asset.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <set>

class QtModelImportSettingsDialog final : public QDialog {
    bool dirty_ = false;
    struct FileState {
        bool exists;
        std::uintmax_t size;
        std::filesystem::file_time_type time;
        bool operator==(const FileState& other) const {
            return exists == other.exists && size == other.size && time == other.time;
        }
    };
    static FileState state(const std::filesystem::path& file) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(file, error);
        if (error == std::errc::no_such_file_or_directory ||
            status.type() == std::filesystem::file_type::not_found) {
            return {false, 0, {}};
        }
        if (error) {
            throw std::filesystem::filesystem_error("Cannot inspect import settings", file, error);
        }
        if (!std::filesystem::is_regular_file(status)) {
            throw std::runtime_error(
                "Model/settings must be regular files, not symlinks or directories");
        }
        return {true, std::filesystem::file_size(file), std::filesystem::last_write_time(file)};
    }

  public:
    QtModelImportSettingsDialog(QWidget* parent, const AssetManager& assets, std::string path)
        : QDialog(parent) {
        // A member may share settings with its source container. Follow only
        // validated project paths and reject malformed owner cycles.
        std::set<std::string> owners;
        auto metadata = modelMetadata(assets, path);
        for (unsigned depth = 0;; ++depth) {
            if (depth >= 8 || !owners.insert(path).second) {
                throw std::runtime_error("Cyclic/deep model settings ownership");
            }
            const auto owner = metadata->value("settings", path);
            if (owner == path || owner.empty()) {
                break;
            }
            (void)assets.resolve(assetContainerPath(owner).generic_string());
            path = owner;
            metadata = modelMetadata(assets, path);
        }
        if (embeddedAsset(path)) {
            throw std::runtime_error("Embedded model has no writable settings owner");
        }
        const bool sidecar = sourceModelAsset(path) || metadata->value("streamedModel", false);
        const auto sourceFile = assets.resolve(path);
        const auto saveFile = assets.resolve(sidecar ? path + ".import.json" : path);
        const auto sourceState = state(sourceFile), saveState = state(saveFile);
        if (!sourceState.exists) {
            throw std::runtime_error("Model source no longer exists");
        }
        const auto originalScale = modelImportScale(*metadata);
        setWindowTitle("Shared model import settings");
        resize(650, 340);
        auto* layout = new QFormLayout(this);
        auto* location = new QLabel(QString::fromStdString(saveFile.u8string()));
        location->setWordWrap(true);
        layout->addRow("Saved file", location);
        auto* note = new QLabel(
            sidecar
                ? "Save updates a small shared import sidecar. Original model bytes stay unchanged. All instances see the new scale; authored collider sizes are NOT automatically changed. Separate from level undo."
                : "Legacy cooked model: Save rewrites its shared model document. All instances see the new scale; authored colliders are NOT automatically resized. Separate from level undo.");
        note->setWordWrap(true);
        layout->addRow(note);
        auto* scale = new QDoubleSpinBox;
        scale->setDecimals(6);
        scale->setRange(.000001, 1000000);
        scale->setSingleStep(.01);
        scale->setValue(originalScale);
        scale->setKeyboardTracking(false);
        layout->addRow("Import scale", scale);
        auto* details = new QLabel(
            QString("Mesh parts: %1\n%2")
                .arg(metadata->contains("parts") ? qulonglong(metadata->at("parts").size()) : 1)
                .arg(QString::fromStdString(metadata->value("warnings", std::string{}))));
        details->setWordWrap(true);
        layout->addRow(details);
        auto* status = new QLabel;
        status->setWordWrap(true);
        layout->addRow(status);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout->addRow(buttons);
        connect(scale, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] {
            dirty_ = true;
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QtModelImportSettingsDialog::reject);
        // Capture the baseline by value: no file/cache pointer survives a save.
        connect(buttons,
                &QDialogButtonBox::accepted,
                this,
                [this, assets, path, sourceFile, saveFile, sourceState, saveState, scale, status] {
                    try {
                        if (!(state(sourceFile) == sourceState) ||
                            !(state(saveFile) == saveState)) {
                            throw std::runtime_error(
                                "Model/settings changed on disk; close and reopen before saving");
                        }
                        saveModelImportScale(assets, path, float(scale->value()));
                        dirty_ = false;
                        accept();
                    } catch (const std::exception& error) {
                        status->setText("Not saved: " + QString::fromUtf8(error.what()));
                    }
                });
    }
    void reject() override {
        if (dirty_ && QMessageBox::question(this,
                                            "Unsaved import settings",
                                            "Discard unapplied import scale?",
                                            QMessageBox::Discard | QMessageBox::Cancel,
                                            QMessageBox::Cancel) != QMessageBox::Discard) {
            return;
        }
        QDialog::reject();
    }
};
