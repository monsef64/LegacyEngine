#pragma once
#include "editor_qt/qt_themes.hpp"
#include "scene/editor_grid.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <algorithm>
#include <array>
#include <stdexcept>

// Qt-native application preferences, separate from project/scene data. ImGui
// style objects and SDL window preferences are deliberately not imported.
struct QtEditorPreferences {
    GridSettings grid;
    bool instancing = true, handles = true;
    // theme: 0 glossy light, 1 dark, 2 system style, then QtThemes::builtin().
    // A custom theme is remembered by path and wins over theme.
    int autosaveSeconds = 120, theme = 0;
    std::string customTheme;
    float zoom = 1, handleSize = 36, handleOpacity = .9f;
    // Component gizmo icons (legacy "Show icons in Level / in Game").
    bool icons = true, iconsInGame = false;
    float iconSize = 36, iconOpacity = .9f;
    // Picture-in-picture view of the selected camera (legacy camera preview).
    bool cameraPreview = true;
    // Collider overlays: every object's collider while editing, and all
    // colliders during Play. gameColliders is a session toggle, not saved.
    bool allColliders = false, gameColliders = false;
    float raycastThickness = 2;
    void load() {
        QSettings s;
        s.beginGroup("editor");
        autosaveSeconds = std::clamp(s.value("autosaveSeconds", 120).toInt(), 0, 3600);
        theme = std::clamp(s.value("theme", 0).toInt(), 0, 2 + int(QtThemes::builtin().size()));
        customTheme = s.value("customTheme").toString().toStdString();
        instancing = s.value("instancing", true).toBool();
        handles = s.value("handles", true).toBool();
        icons = s.value("icons", true).toBool();
        iconsInGame = s.value("iconsInGame", false).toBool();
        cameraPreview = s.value("cameraPreview", true).toBool();
        auto finite = [&](const char* key, float fallback, float low, float high) {
            const float value = s.value(key, fallback).toFloat();
            return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
        };
        zoom = finite("zoom", 1, .1f, 5);
        handleSize = finite("handleSize", 36, 8, 128);
        handleOpacity = finite("handleOpacity", .9f, 0, 1);
        iconSize = finite("iconSize", 36, 8, 128);
        iconOpacity = finite("iconOpacity", .9f, 0, 1);
        allColliders = s.value("allColliders", false).toBool();
        raycastThickness = finite("raycastThickness", 2, 1, 8);
        grid.visible = s.value("gridVisible", true).toBool();
        grid.cells = std::clamp(s.value("gridCells", 64).toInt(), 2, 512);
        grid.plane = std::clamp(s.value("gridPlane", 0).toInt(), 0, 2);
        grid.spacing = finite("gridSpacing", 1, .01f, 1000);
        grid.position = {finite("gridX", 0, -100000, 100000),
                         finite("gridY", 0, -100000, 100000),
                         finite("gridZ", 0, -100000, 100000)};
        grid.color = {
            finite("gridR", .35f, 0, 1), finite("gridG", .35f, 0, 1), finite("gridB", .35f, 0, 1)};
    }
    void save() const {
        QSettings s;
        s.beginGroup("editor");
        s.setValue("autosaveSeconds", autosaveSeconds);
        s.setValue("theme", theme);
        s.setValue("customTheme", QString::fromStdString(customTheme));
        s.setValue("instancing", instancing);
        s.setValue("handles", handles);
        s.setValue("zoom", zoom);
        s.setValue("handleSize", handleSize);
        s.setValue("handleOpacity", handleOpacity);
        s.setValue("icons", icons);
        s.setValue("iconsInGame", iconsInGame);
        s.setValue("cameraPreview", cameraPreview);
        s.setValue("iconSize", iconSize);
        s.setValue("iconOpacity", iconOpacity);
        s.setValue("allColliders", allColliders);
        s.setValue("raycastThickness", raycastThickness);
        s.setValue("gridVisible", grid.visible);
        s.setValue("gridCells", grid.cells);
        s.setValue("gridPlane", grid.plane);
        s.setValue("gridSpacing", grid.spacing);
        s.setValue("gridX", grid.position.x);
        s.setValue("gridY", grid.position.y);
        s.setValue("gridZ", grid.position.z);
        s.setValue("gridR", grid.color.x);
        s.setValue("gridG", grid.color.y);
        s.setValue("gridB", grid.color.z);
        s.sync();
        if (s.status() != QSettings::NoError) {
            throw std::runtime_error("Cannot save Qt editor preferences");
        }
    }
};
inline bool editQtPreferences(QWidget* parent,
                              QtEditorPreferences& current,
                              const std::vector<std::filesystem::path>& themeFolders = {}) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Qt editor preferences");
    auto* form = new QFormLayout(&dialog);
    auto* theme = new QComboBox;
    theme->addItems({"Glossy light", "Dark", "System style"});
    for (const auto& [name, colors] : QtThemes::builtin()) {
        (void)colors;
        theme->addItem(QString::fromUtf8(name));
    }
    // Custom .toml themes (legacy format) from the project and engine folders.
    std::string themeErrors;
    const auto custom = QtThemes::discover(themeFolders, themeErrors);
    const int customStart = theme->count();
    for (const auto& entry : custom) {
        theme->addItem("Custom: " + QString::fromStdString(entry.label));
    }
    int selected = std::clamp(current.theme, 0, customStart - 1);
    for (std::size_t i = 0; i < custom.size(); ++i) {
        if (custom[i].path.string() == current.customTheme) {
            selected = customStart + int(i);
        }
    }
    theme->setCurrentIndex(selected);
    form->addRow("Theme", theme);
    if (!themeErrors.empty()) {
        auto* errors = new QLabel(QString::fromStdString(themeErrors));
        errors->setWordWrap(true);
        form->addRow("Theme files with errors", errors);
    }
    auto checkbox = [&](const QString& name, bool value) {
        auto* field = new QCheckBox;
        field->setChecked(value);
        form->addRow(name, field);
        return field;
    };
    auto number = [&](const QString& name, double value, double low, double high, int decimals) {
        auto* field = new QDoubleSpinBox;
        field->setDecimals(decimals);
        field->setRange(low, high);
        field->setValue(value);
        form->addRow(name, field);
        return field;
    };
    auto* autosave = number("Autosave seconds (0 = off)", current.autosaveSeconds, 0, 3600, 0);
    auto* instancing = checkbox("GPU instancing", current.instancing);
    auto* handles = checkbox("Transform handles", current.handles);
    auto* size = number("Handle size", current.handleSize, 8, 128, 0);
    auto* opacity = number("Handle opacity", current.handleOpacity, 0, 1, 2);
    auto* icons = checkbox("Component icons", current.icons);
    auto* iconsInGame = checkbox("Component icons in Game view", current.iconsInGame);
    auto* cameraPreview = checkbox("Camera preview of the selected camera", current.cameraPreview);
    auto* iconSize = number("Icon size", current.iconSize, 8, 128, 0);
    auto* iconOpacity = number("Icon opacity", current.iconOpacity, 0, 1, 2);
    auto* colliders = checkbox("Always show colliders", current.allColliders);
    auto* raycast = number("Raycast line thickness (px)", current.raycastThickness, 1, 8, 1);
    auto* zoom = number("Scroll zoom speed", current.zoom, .1, 5, 2);
    auto* visible = checkbox("Scene grid", current.grid.visible);
    auto* plane = new QComboBox;
    plane->addItems({"XZ", "XY", "YZ"});
    plane->setCurrentIndex(current.grid.plane);
    form->addRow("Grid plane", plane);
    auto* cells = number("Grid cells", current.grid.cells, 2, 512, 0);
    auto* spacing = number("Grid spacing", current.grid.spacing, .01, 1000, 2);
    std::array<QDoubleSpinBox*, 3> position{}, color{};
    const float positions[]{
        current.grid.position.x, current.grid.position.y, current.grid.position.z};
    const float colors[]{current.grid.color.x, current.grid.color.y, current.grid.color.z};
    for (int i = 0; i < 3; ++i) {
        position[i] =
            number("Grid position " + QString(QChar('X' + i)), positions[i], -100000, 100000, 3);
        color[i] = number("Grid color " + QString(QChar("RGB"[i])), colors[i], 0, 1, 2);
    }
    auto* note = new QLabel(
        "Autosave only updates an existing scene, skips unapplied drafts and active drags, and never opens save dialogs. Preferences are separate from scene undo.");
    note->setWordWrap(true);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            auto next = current;
            next.customTheme.clear();
            next.theme = theme->currentIndex();
            if (next.theme >= customStart) {
                next.customTheme = custom[size_t(next.theme - customStart)].path.string();
                next.theme = 1; // Fallback while the file is unavailable.
            }
            next.autosaveSeconds = int(autosave->value());
            next.instancing = instancing->isChecked();
            next.handles = handles->isChecked();
            next.handleSize = float(size->value());
            next.handleOpacity = float(opacity->value());
            next.icons = icons->isChecked();
            next.iconsInGame = iconsInGame->isChecked();
            next.cameraPreview = cameraPreview->isChecked();
            next.iconSize = float(iconSize->value());
            next.iconOpacity = float(iconOpacity->value());
            next.allColliders = colliders->isChecked();
            next.raycastThickness = float(raycast->value());
            next.zoom = float(zoom->value());
            next.grid.visible = visible->isChecked();
            next.grid.plane = plane->currentIndex();
            next.grid.cells = int(cells->value());
            next.grid.spacing = float(spacing->value());
            next.grid.position = {float(position[0]->value()),
                                  float(position[1]->value()),
                                  float(position[2]->value())};
            next.grid.color = {
                float(color[0]->value()), float(color[1]->value()), float(color[2]->value())};
            if (!next.grid.valid()) {
                throw std::runtime_error("Invalid grid settings");
            }
            next.save();
            current = next;
            dialog.accept();
        } catch (const std::exception& error) {
            QMessageBox::warning(&dialog, "Preferences", QString::fromUtf8(error.what()));
        }
    });
    return dialog.exec() == QDialog::Accepted;
}
