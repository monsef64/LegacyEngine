#pragma once
#include "materials/material_io.hpp"
#include "project/project_io.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

class QtModelPartsDialog final : public QDialog {
    bool dirty_ = false, applied_ = false;
    struct Row {
        Entity entity;
        std::string model, material;
        unsigned overrides;
        QLineEdit* path;
        QCheckBox* reset;
    };
    std::vector<Row> rows_;

  public:
    QtModelPartsDialog(QWidget* parent,
                       World& world,
                       Entity root,
                       const std::filesystem::path& assetRoot)
        : QDialog(parent) {
        setWindowTitle("Model parts — scene material assignments");
        resize(800, 540);
        auto* layout = new QVBoxLayout(this);
        auto* note = new QLabel(
            "Renderers on this object and its descendants. Changes affect scene instances only, never imported model files. Enter project-relative .mat paths, or empty for legacy material. Reset clears instance overrides only when checked.");
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto* body = new QWidget;
        auto* form = new QFormLayout(body);
        scroll->setWidget(body);
        layout->addWidget(scroll);
        for (auto entity : world.entities()) {
            const auto* mesh = world.tryGet<MeshRenderer>(entity);
            if (!mesh || world.has<TerrainTreeMember>(entity)) {
                continue;
            }
            auto ancestor = entity;
            bool included = false;
            for (unsigned depth = 0; depth < 128 && world.alive(ancestor); ++depth) {
                if (ancestor == root) {
                    included = true;
                    break;
                }
                ancestor = getParent(world, ancestor);
            }
            if (!included) {
                continue;
            }
            auto* row = new QWidget;
            auto* horizontal = new QHBoxLayout(row);
            horizontal->setContentsMargins(0, 0, 0, 0);
            auto* path = new QLineEdit(QString::fromStdString(mesh->material));
            path->setMaxLength(4096);
            auto* reset = new QCheckBox("Reset overrides");
            horizontal->addWidget(path);
            horizontal->addWidget(reset);
            const auto* name = world.tryGet<ObjectName>(entity);
            form->addRow(QString("%1 [%2:%3]")
                             .arg(name ? QString::fromStdString(name->value) : QString("Part"))
                             .arg(entity.index)
                             .arg(entity.generation),
                         row);
            path->setToolTip(QString::fromStdString(mesh->model));
            rows_.push_back(
                {entity, mesh->model, mesh->material, mesh->materialOverrides, path, reset});
            connect(path, &QLineEdit::textEdited, this, [this] { dirty_ = true; });
            connect(reset, &QCheckBox::toggled, this, [this] { dirty_ = true; });
        }
        if (rows_.empty()) {
            form->addRow(new QLabel("No authored renderer parts under this object."));
        }
        auto* status = new QLabel;
        status->setWordWrap(true);
        layout->addWidget(status);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QtModelPartsDialog::reject);
        connect(
            buttons->button(QDialogButtonBox::Apply),
            &QPushButton::clicked,
            this,
            [this, &world, root, assetRoot, status] {
                try {
                    if (!world.alive(root)) {
                        throw std::runtime_error("Selected root no longer exists");
                    }
                    AssetManager assets;
                    assets.root = assetRoot;
                    std::vector<std::pair<Entity, MeshRenderer>> changes;
                    for (const auto& row : rows_) {
                        const auto path = row.path->text().toStdString();
                        if (path == row.material && !row.reset->isChecked()) {
                            continue;
                        }
                        const auto* live = world.tryGet<MeshRenderer>(row.entity);
                        if (!world.alive(row.entity) || !live || live->model != row.model ||
                            live->material != row.material ||
                            live->materialOverrides != row.overrides) {
                            throw std::runtime_error(
                                "Part changed while editing; reopen this dialog");
                        }
                        bool stillUnderRoot = false;
                        auto ancestor = row.entity;
                        for (unsigned depth = 0; depth < 128 && world.alive(ancestor); ++depth) {
                            if (ancestor == root) {
                                stillUnderRoot = true;
                                break;
                            }
                            ancestor = getParent(world, ancestor);
                        }
                        if (!stillUnderRoot || world.has<TerrainTreeMember>(row.entity)) {
                            throw std::runtime_error("Part hierarchy changed; reopen this dialog");
                        }
                        if (!path.empty()) {
                            if (assetRoot.empty()) {
                                throw std::runtime_error("Open a project first");
                            }
                            (void)loadMaterial(assets, path);
                        }
                        auto value = *live;
                        value.material = path;
                        if (row.reset->isChecked()) {
                            value.materialOverrides = 0;
                        }
                        value.materialLease.reset();
                        changes.emplace_back(row.entity, std::move(value));
                    }
                    if (!changes.empty()) {
                        auto before = world.snapshot();
                        try {
                            for (const auto& change : changes) {
                                world.add(change.first, change.second);
                            }
                        } catch (...) {
                            world.adopt(std::move(*before));
                            throw;
                        }
                        applied_ = true;
                    }
                    dirty_ = false;
                    accept();
                } catch (const std::exception& error) {
                    status->setText("Not applied: " + QString::fromUtf8(error.what()));
                }
            });
    }
    bool applied() const {
        return applied_;
    }
    void reject() override {
        if (dirty_ && QMessageBox::question(this,
                                            "Unapplied part assignments",
                                            "Discard unapplied model-part assignments?",
                                            QMessageBox::Discard | QMessageBox::Cancel,
                                            QMessageBox::Cancel) != QMessageBox::Discard) {
            return;
        }
        QDialog::reject();
    }
};
