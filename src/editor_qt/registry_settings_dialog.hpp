#pragma once
#include "project/layers.hpp"
#include "project/tags.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <set>

// Each registry has its own explicit save: never silently save two sidecars
// when only one can be replaced successfully. Live registries change after IO.
inline bool editQtRegistry(QWidget* parent, const AssetManager& assets, bool tags) {
    const auto oldTags = TagSettings::names;
    const auto oldNames = LayerSettings::names;
    const auto oldCollisions = LayerSettings::collisions;
    std::string error;
    auto names = oldNames;
    auto collisions = oldCollisions;
    auto tagNames = oldTags;
    if (tags) {
        TagSettings loaded;
        loaded.load(assets);
        tagNames = TagSettings::names;
        error = loaded.error;
        TagSettings::names = oldTags;
    } else {
        LayerSettings loaded;
        loaded.load(assets);
        names = LayerSettings::names;
        collisions = LayerSettings::collisions;
        error = loaded.error;
        LayerSettings::names = oldNames;
        LayerSettings::collisions = oldCollisions;
    }
    if (!error.empty()) {
        QMessageBox::warning(parent, "Cannot load project registry", QString::fromStdString(error));
        return false;
    }
    QDialog dialog(parent);
    dialog.setWindowTitle(tags ? "Project tags" : "Project layers and collisions");
    dialog.resize(tags ? 500 : 850, 600);
    auto* layout = new QVBoxLayout(&dialog);
    auto* note = new QLabel(
        tags
            ? "One tag per line, excluding the built-in Untagged tag. Renaming/removing a tag does not rewrite existing object assignments. Saved separately from level undo."
            : "Layer indices are stable; Default cannot be renamed. Collision toggles are symmetric. Renaming/clearing a layer affects existing objects using its index. Saved separately from level undo.");
    note->setWordWrap(true);
    layout->addWidget(note);
    QPlainTextEdit* tagEditor = nullptr;
    QTableWidget* nameEditor = nullptr;
    QTableWidget* matrix = nullptr;
    if (tags) {
        tagEditor = new QPlainTextEdit;
        QStringList lines;
        for (std::size_t i = 1; i < tagNames.size(); ++i) {
            lines.push_back(QString::fromStdString(tagNames[i]));
        }
        tagEditor->setPlainText(lines.join('\n'));
        layout->addWidget(tagEditor);
    } else {
        auto* tabs = new QTabWidget;
        nameEditor = new QTableWidget(32, 1);
        nameEditor->setHorizontalHeaderLabels({"Layer name"});
        nameEditor->horizontalHeader()->setStretchLastSection(true);
        QStringList indices;
        QStringList layerLabels;
        for (int i = 0; i < 32; ++i) {
            indices.push_back(QString::number(i));
            layerLabels.push_back(names[i].empty()
                                      ? QString("Unnamed Layer %1").arg(i)
                                      : QString::fromStdString(names[i]));
            auto* item = new QTableWidgetItem(QString::fromStdString(names[i]));
            if (i == 0) {
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            }
            nameEditor->setItem(i, 0, item);
        }
        nameEditor->setVerticalHeaderLabels(indices);
        tabs->addTab(nameEditor, "Names");
        matrix = new QTableWidget(32, 32);
        matrix->setHorizontalHeaderLabels(layerLabels);
        matrix->setVerticalHeaderLabels(layerLabels);
        matrix->verticalHeader()->setMinimumWidth(120);
        for (int i = 0; i < 32; ++i) {
            matrix->setColumnWidth(
                i, qBound(76, matrix->fontMetrics().horizontalAdvance(layerLabels[i]) + 16, 150));
            matrix->horizontalHeaderItem(i)->setToolTip(layerLabels[i]);
            matrix->verticalHeaderItem(i)->setToolTip(layerLabels[i]);
            for (int j = 0; j < 32; ++j) {
                auto* item = new QTableWidgetItem;
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
                item->setCheckState(collisions[i] & (1u << j) ? Qt::Checked : Qt::Unchecked);
                matrix->setItem(i, j, item);
            }
        }
        QObject::connect(
            matrix, &QTableWidget::itemChanged, matrix, [matrix](QTableWidgetItem* item) {
                const QSignalBlocker blocker(matrix);
                matrix->item(item->column(), item->row())->setCheckState(item->checkState());
            });
        tabs->addTab(matrix, "Collision matrix");
        layout->addWidget(tabs);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            if (tags) {
                const auto bytes = tagEditor->toPlainText().toUtf8();
                if (bytes.size() > 32768) {
                    throw std::runtime_error("Tags exceed 32 KiB");
                }
                std::vector<std::string> next{"Untagged"};
                std::set<std::string> unique{"Untagged"};
                for (const auto& line : tagEditor->toPlainText().split('\n')) {
                    if (line.isEmpty()) {
                        continue;
                    }
                    auto name = line.toStdString();
                    if (!TagSettings::valid(name) || !unique.insert(name).second) {
                        throw std::runtime_error("Invalid or duplicate tag");
                    }
                    next.push_back(std::move(name));
                }
                if (next.size() > 129) {
                    throw std::runtime_error("Maximum 128 custom tags");
                }
                writeJsonFile(
                    TagSettings::file(assets),
                    Json{{"version", 1},
                         {"tags", std::vector<std::string>(next.begin() + 1, next.end())}});
                TagSettings::names = std::move(next);
            } else {
                auto nextNames = names;
                std::array<std::uint32_t, 32> nextMatrix{};
                std::set<std::string> unique;
                for (int i = 0; i < 32; ++i) {
                    nextNames[i] = nameEditor->item(i, 0)->text().toStdString();
                    if (nextNames[i].size() > 64 ||
                        (!nextNames[i].empty() && !unique.insert(nextNames[i]).second)) {
                        throw std::runtime_error("Layer names must be unique and at most 64 bytes");
                    }
                    for (int j = 0; j < 32; ++j) {
                        if (matrix->item(i, j)->checkState() == Qt::Checked) {
                            nextMatrix[i] |= 1u << j;
                        }
                    }
                }
                if (nextNames[0] != "Default") {
                    throw std::runtime_error("Default layer cannot be changed");
                }
                writeJsonFile(
                    LayerSettings::file(assets),
                    Json{{"version", 1}, {"names", nextNames}, {"collisions", nextMatrix}});
                LayerSettings::names = std::move(nextNames);
                LayerSettings::collisions = nextMatrix;
            }
            dialog.accept();
        } catch (const std::exception& failure) {
            QMessageBox::warning(
                &dialog, "Cannot save registry", QString::fromUtf8(failure.what()));
        }
    });
    return dialog.exec() == QDialog::Accepted;
}
