#pragma once
#include "project/rendering_settings.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>

// Explicitly saved project sidecar; Cancel never mutates live settings. Qt owns
// the context: do not call RenderingSettings::apply (the SDL swap-interval path).
inline bool
editQtRenderSettings(QWidget* parent, const AssetManager& assets, RenderingSettings& current) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Project rendering settings");
    auto* layout = new QFormLayout(&dialog);
    auto* location = new QLabel(QString::fromStdString(RenderingSettings::file(assets).u8string()));
    location->setWordWrap(true);
    layout->addRow(location);
    auto* mode = new QComboBox;
    mode->addItems({"Directional CSM", "Single-map compatibility"});
    mode->setCurrentIndex(current.shadows.mode);
    layout->addRow("Shadow mode", mode);
    auto* resolution = new QComboBox;
    for (int size : {256, 512, 1024, 2048}) {
        resolution->addItem(QString::number(size), size);
    }
    resolution->setCurrentIndex(resolution->findData(current.shadows.resolution));
    layout->addRow("Shadow resolution", resolution);
    auto* quality = new QComboBox;
    quality->addItems(
        {"Full resolution", "Half resolution", "Quarter resolution", "Eighth resolution"});
    quality->setCurrentIndex(current.textureQuality);
    layout->addRow("Texture quality", quality);
    auto checkbox = [&](const QString& label, bool checked) {
        auto* box = new QCheckBox;
        box->setChecked(checked);
        layout->addRow(label, box);
        return box;
    };
    auto* soft = checkbox("Soft shadows", current.shadows.soft);
    auto* compression = checkbox("Texture compression", current.textureCompression);
    auto* throttle = checkbox("Animation throttling", current.animationThrottling);
    auto* vsync = checkbox("Game VSync", current.vsync);
    auto* note =
        new QLabel("Saved separately from scene undo/redo. Game VSync is a player setting; "
                   "it does not change the Qt editor's swap interval. Texture changes "
                   "follow the engine's normal resource refresh behavior.");
    note->setWordWrap(true);
    layout->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            auto next = current;
            next.shadows = {
                mode->currentIndex(), resolution->currentData().toInt(), soft->isChecked()};
            if (!next.shadows.valid()) {
                throw std::runtime_error("Invalid shadow settings");
            }
            next.textureQuality = quality->currentIndex();
            next.textureCompression = compression->isChecked();
            next.animationThrottling = throttle->isChecked();
            next.vsync = vsync->isChecked();
            next.save(assets);
            current = std::move(next);
            current.applyBudget();
            TextureQuality::project = current.textureQuality;
            TextureQuality::compression = current.textureCompression;
            dialog.accept();
        } catch (const std::exception& error) {
            QMessageBox::warning(
                &dialog, "Cannot save rendering settings", QString::fromUtf8(error.what()));
        }
    });
    return dialog.exec() == QDialog::Accepted;
}
