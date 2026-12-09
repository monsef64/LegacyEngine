#pragma once
#include "animation/animation_clip.hpp"
#include "animation/animator_controller.hpp"
#include "assets/assets.hpp"
#include "project/json_io.hpp"
#include "terrain/terrain_io.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QVBoxLayout>
#include <set>

namespace QtDocumentViewers {
inline void
showDocument(QWidget* parent, const QString& title, const QString& info, const QString& text) {
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.resize(920, 680);
    auto* layout = new QVBoxLayout(&dialog);
    auto* note = new QLabel(info);
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* editor = new QPlainTextEdit;
    editor->setReadOnly(true);
    editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    editor->setPlainText(text);
    layout->addWidget(editor);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

inline void viewTextAsset(QWidget* parent, const AssetManager& assets, const std::string& path) {
    const auto file = assets.resolve(path);
    const auto size = std::filesystem::file_size(file);
    if (size > 8 * 1024 * 1024) {
        throw std::runtime_error("Text viewer limit is 8 MiB");
    }
    QFile input(QString::fromStdString(file.u8string()));
    if (!input.open(QIODevice::ReadOnly)) {
        throw std::runtime_error(input.errorString().toStdString());
    }
    const auto bytes = input.readAll();
    const auto text = QString::fromUtf8(bytes);
    const QString info =
        QString::fromStdString(path) +
        QString(" — %1 bytes, %2 lines; read-only. Invalid UTF-8 bytes are replaced. "
                "Editing scripts and text belongs to the scripting tools migration.")
            .arg(size)
            .arg(text.count(QLatin1Char('\n')) + 1);
    showDocument(parent, QString::fromStdString(path), info, text);
}

inline void
viewControllerAsset(QWidget* parent, const AssetManager& assets, const std::string& path) {
    const auto definition = Animators::loadController(assets, path);
    QString text;
    text += "Animator controller — read-only\n";
    text += QString::fromStdString(path) + "\n\n";
    text += "Entry state: " +
            (definition->entry.empty() ? QString("(none)")
                                       : QString::fromStdString(definition->entry)) +
            "\n";
    text += QString("Parameters: %1    States: %2    Transitions: %3\n\n")
                .arg(definition->parameters.size())
                .arg(definition->states.size())
                .arg(definition->transitions.size());
    text += "Parameters:\n";
    if (definition->parameters.empty()) {
        text += "  (none)\n";
    }
    for (const auto& parameter : definition->parameters) {
        const auto type = parameter.value.type == AnimatorParameterType::Bool  ? "Bool"
                          : parameter.value.type == AnimatorParameterType::Int ? "Int"
                                                                               : "Float";
        text += "  " + QString::fromStdString(parameter.name) + " : " + type + " = " +
                QString::number(parameter.value.number) + "\n";
    }
    text += "\nStates:\n";
    if (definition->states.empty()) {
        text += "  (none)\n";
    }
    std::set<std::string> clips;
    for (const auto& state : definition->states) {
        text += "  " + QString::fromStdString(state.name) + "  [" +
                QString::fromStdString(state.id) +
                "]  clip: " + QString::fromStdString(state.clip) +
                (state.loop ? "  (looping)" : "  (one-shot)") + "\n";
        clips.insert(state.clip);
    }
    text += "\nClip checks:\n";
    if (clips.empty()) {
        text += "  (no clips)\n";
    }
    for (const auto& clip : clips) {
        try {
            (void)loadAnimationClip(assets, clip);
            text += "  OK      " + QString::fromStdString(clip) + "\n";
        } catch (const std::exception& error) {
            text += "  ERROR   " + QString::fromStdString(clip) + " — " +
                    QString::fromUtf8(error.what()) + "\n";
        }
    }
    text += "\nTransitions:\n";
    if (definition->transitions.empty()) {
        text += "  (none)\n";
    }
    for (const auto& transition : definition->transitions) {
        text += "  " +
                (transition.from == "*" ? QString("Any State")
                                        : QString::fromStdString(transition.from)) +
                " → " + QString::fromStdString(transition.to) + "    fade " +
                QString::number(transition.fade) + " s" +
                (transition.hasExitTime ? "    exit time " + QString::number(transition.exitTime)
                                        : "    no exit time") +
                "\n";
        for (const auto& condition : transition.conditions) {
            text += "      when " + QString::fromStdString(condition.parameter) + " " +
                    QString::fromStdString(condition.comparison) + " " +
                    QString::number(condition.value) + "\n";
        }
    }
    text += "\nGraph authoring belongs to the animation editor migration. This view is "
            "read-only and executes no Animator logic.\n";
    showDocument(parent,
                 "Animator controller — read-only",
                 "Read-only controller summary with per-clip load checks. No parameters, "
                 "transitions or events are executed.",
                 text);
}

inline void viewTerrainAsset(QWidget* parent, const AssetManager& assets, const std::string& path) {
    const auto file = assets.resolve(path);
    if (std::filesystem::file_size(file) > 32 * 1024 * 1024) {
        throw std::runtime_error("Terrain viewer limit is 32 MiB");
    }
    const auto data = Terrains::parse(readJsonFile(file, 32 * 1024 * 1024));
    QString text;
    text += "Terrain asset — read-only\n";
    text += QString::fromStdString(path) + "\n\n";
    text += QString("Resolution: %1 × %1 samples\n").arg(data->resolution);
    text += QString("Size: %1 m\n").arg(data->size);
    text += QString("Texture reference span: %1 m\n").arg(data->textureSize);
    text += "Perimeter edge displacement (-Z, +X, +Z, -X): " + QString::number(data->edges[0]) +
            ", " + QString::number(data->edges[1]) + ", " + QString::number(data->edges[2]) + ", " +
            QString::number(data->edges[3]) + "\n";
    text += "Lightmap: " +
            (data->lightmap.empty() ? QString("(none)") : QString::fromStdString(data->lightmap)) +
            "\n\nLayers:\n";
    for (std::size_t index = 0; index < data->layers.size(); ++index) {
        const auto& layer = data->layers[index];
        text += "  Layer " + QString::number(uint(index + 1)) + ": " +
                (layer.texture.empty() ? QString("(no texture)")
                                       : QString::fromStdString(layer.texture)) +
                "\n";
        if (!layer.normalMap.empty()) {
            text += "    normal map: " + QString::fromStdString(layer.normalMap) + "\n";
        }
        if (!layer.material.empty()) {
            text += "    material: " + QString::fromStdString(layer.material) + "\n";
        }
        text += "    tiling: " + QString::number(layer.tiling) + "\n";
    }
    text += "\nGrass prototypes: " + QString::number(data->grassTypes.size()) +
            "    instances: " + QString::number(data->grass.size()) + "\n";
    text += "Tree prototypes: " + QString::number(data->treeTypes.size()) +
            "    instances: " + QString::number(data->trees.size()) + "\n";
    text += "\nTerrain authoring belongs to the Terrain Inspector migration. This view is "
            "read-only and does not generate thumbnails or modify the asset.\n";
    showDocument(parent,
                 "Terrain asset — read-only",
                 "Read-only terrain summary parsed with the engine terrain decoder.",
                 text);
}
} // namespace QtDocumentViewers
