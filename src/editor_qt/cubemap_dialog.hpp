#pragma once
#include "assets/cubemap.hpp"
#include "editor_qt/property_form.hpp"
#include "editor_qt/scene_view.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

inline CubemapAsset parseQtCubemapDraft(const Json& document, const AssetManager& assets) {
    if (document.at("format") != "LegacyEngineCubemap" || document.at("version") != 1) {
        throw std::runtime_error("Invalid cubemap format/version");
    }
    CubemapAsset result;
    for (int index = 0; index < 6; ++index) {
        auto& path = result.faces[index];
        path = document.at("faces").at(CubemapAsset::names[index]).get<std::string>();
        if (!materialTexturePath(path)) {
            throw std::runtime_error("Invalid cubemap face texture");
        }
        if (!path.empty()) {
            (void)assets.resolve(path);
        }
    }
    return result;
}
inline void
previewQtCubemap(QWidget* parent, const AssetManager& assets, const CubemapAsset& cubemap) {
    World isolated; // Outlives QDialog and all renderer/context cleanup.
    auto entity = isolated.create();
    isolated.add(entity, Transform{});
    Skybox sky;
    sky.right = cubemap.faces[0];
    sky.left = cubemap.faces[1];
    sky.top = cubemap.faces[2];
    sky.bottom = cubemap.faces[3];
    sky.front = cubemap.faces[4];
    sky.back = cubemap.faces[5];
    isolated.add(entity, std::move(sky));
    QDialog dialog(parent);
    dialog.setWindowTitle("Cubemap draft preview");
    dialog.resize(900, 650);
    auto* layout = new QVBoxLayout(&dialog);
    auto* status = new QLabel(
        "Draft-only six-face skybox. Alt+left to orbit; no scene assignment or asset save occurs. Face decode/compatibility errors are reported by the renderer.");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto* view = new QtSceneView(isolated);
    QtEditorPreferences preferences;
    preferences.handles = false;
    preferences.grid.visible = false;
    view->setPreferences(preferences);
    view->setAssetRoot(assets.root);
    view->reportError = [status](const QString& error) { status->setText("Preview: " + error); };
    layout->addWidget(view);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [view] { view->update(); });
    timer.start(33);
    dialog.exec();
    timer.stop();
    view->reportError = {};
}

class QtCubemapDialog final : public QDialog {
    bool dirty_ = false;

  public:
    QtCubemapDialog(QWidget* parent, const AssetManager& assets, const std::string& path)
        : QDialog(parent) {
        if (!cubemapAsset(path)) {
            throw std::runtime_error("Choose a .cubemap asset");
        }
        const auto file = assets.resolve(path);
        const auto baseline = readJsonFile(file, 64 * 1024);
        (void)parseQtCubemapDraft(baseline, assets);
        setWindowTitle("Shared cubemap asset");
        resize(800, 650);
        auto* layout = new QVBoxLayout(this);
        auto* note = new QLabel(
            QString::fromStdString(path) +
            "\nRight/left/top/bottom/front/back are +X/−X/+Y/−Y/−Z/+Z faces. Shared asset: Save affects all users. Separate from scene undo. Preview does not save.");
        note->setTextFormat(Qt::PlainText);
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* form = new QtPropertyForm;
        form->setAssetRoot(assets.root);
        form->setDocument(baseline, "CubemapAsset");
        form->onDraftChanged = [this] { dirty_ = true; };
        layout->addWidget(form);
        auto* status = new QLabel;
        status->setWordWrap(true);
        status->setTextFormat(Qt::PlainText);
        layout->addWidget(status);
        form->onError = [status](const QString& error) { status->setText(error); };
        auto* preview = new QPushButton("Preview current draft…");
        layout->addWidget(preview);
        connect(preview, &QPushButton::clicked, this, [this, assets, form, status] {
            try {
                previewQtCubemap(this, assets, parseQtCubemapDraft(form->draft(), assets));
            } catch (const std::exception& error) {
                status->setText("Cannot preview: " + QString::fromUtf8(error.what()));
            }
        });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QtCubemapDialog::reject);
        connect(buttons,
                &QDialogButtonBox::accepted,
                this,
                [this, assets, path, file, baseline, form, status] {
                    try {
                        const auto draft = parseQtCubemapDraft(form->draft(), assets);
                        if (readJsonFile(file, 64 * 1024) != baseline) {
                            throw std::runtime_error(
                                "Cubemap changed on disk; close and reopen before saving");
                        }
                        saveCubemap(assets, path, draft);
                        ++modelAssetRevision;
                        dirty_ = false;
                        accept();
                    } catch (const std::exception& error) {
                        status->setText("Not saved: " + QString::fromUtf8(error.what()));
                    }
                });
    }
    void reject() override {
        if (dirty_ && QMessageBox::question(this,
                                            "Unsaved cubemap",
                                            "Discard unsaved cubemap edits?",
                                            QMessageBox::Discard | QMessageBox::Cancel,
                                            QMessageBox::Cancel) != QMessageBox::Discard) {
            return;
        }
        QDialog::reject();
    }
};
