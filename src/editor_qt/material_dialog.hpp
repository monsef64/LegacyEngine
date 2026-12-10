#pragma once
#include "editor_qt/property_form.hpp"
#include "materials/material_io.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QMessageBox>

class QtMaterialDialog final : public QDialog {
    AssetManager assets_;
    std::string path_;
    Json baseline_;
    bool creating_ = false, dirty_ = false;
    QtPropertyForm* form_;
    QLabel* status_;

  public:
    // Creation reserves no filename and writes nothing until explicit Save.
    QtMaterialDialog(QWidget* parent,
                     const std::filesystem::path& root,
                     std::string path,
                     bool create)
        : QDialog(parent), path_(std::move(path)), creating_(create) {
        assets_.root = root;
        if (root.empty() || !materialAsset(path_)) {
            throw std::runtime_error("Choose a project .mat path first");
        }
        if (create && std::filesystem::exists(assets_.resolve(path_))) {
            throw std::runtime_error("New material path already exists");
        }
        baseline_ = create ? materialJson(MaterialProperties{})
                           : readJsonFile(assets_.resolve(path_), 64 * 1024, path_);
        (void)parseMaterial(baseline_);
        setWindowTitle(create ? "Create shared material" : "Edit shared material");
        resize(760, 660);
        auto* layout = new QVBoxLayout(this);
        auto* note = new QLabel(
            QString::fromStdString(path_) +
            "\nShared asset: Save affects every user of this .mat. Not covered by level undo. Closing without Save leaves the file untouched.");
        note->setWordWrap(true);
        layout->addWidget(note);
        form_ = new QtPropertyForm;
        form_->setAssetRoot(root);
        form_->setDocument(baseline_, "MaterialAsset");
        form_->onDraftChanged = [this] { dirty_ = true; };
        layout->addWidget(form_);
        status_ = new QLabel;
        status_->setWordWrap(true);
        layout->addWidget(status_);
        form_->onError = [this](const QString& error) { status_->setText(error); };
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QtMaterialDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            try {
                const auto material = parseMaterial(form_->draft());
                if (creating_) {
                    if (std::filesystem::exists(assets_.resolve(path_))) {
                        throw std::runtime_error(
                            "Path appeared while editing; choose another new filename");
                    }
                } else {
                    const auto live = readJsonFile(assets_.resolve(path_), 64 * 1024, path_);
                    if (live != baseline_) {
                        throw std::runtime_error(
                            "Material changed on disk; close and reopen to avoid overwriting external edits");
                    }
                }
                saveMaterial(assets_, path_, material);
                dirty_ = false;
                accept();
            } catch (const std::exception& error) {
                status_->setText("Not saved: " + QString::fromUtf8(error.what()));
            }
        });
    }
    void reject() override {
        if (dirty_ && QMessageBox::question(this,
                                            "Unsaved material",
                                            "Discard unsaved shared-material edits?",
                                            QMessageBox::Discard | QMessageBox::Cancel,
                                            QMessageBox::Cancel) != QMessageBox::Discard) {
            return;
        }
        QDialog::reject();
    }
};
