#pragma once
#include "project/project_io.hpp"
#include "scripting/luau_exports.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

// Edit existing exported reference values only. No VM, source parsing, asset
// writes, declaration refresh, or script attachment creation is performed.
inline bool editQtScriptReferences(QWidget* parent, World& world, Entity owner) {
    const auto* initial = world.tryGet<LuauScript>(owner);
    if (!initial) {
        QMessageBox::information(parent, "Script references", "This object has no Luau scripts.");
        return false;
    }
    struct Draft {
        std::size_t slot;
        std::string source, field, type;
        Entity original;
        std::vector<Entity> choices;
        QComboBox* selector;
    };
    std::vector<Draft> drafts;
    QDialog dialog(parent);
    dialog.setWindowTitle("Luau entity-reference fields");
    dialog.resize(640, 520);
    auto* layout = new QVBoxLayout(&dialog);
    auto* help = new QLabel(
        "Existing exported reference fields only. Apply changes scene assignments, not script source or declarations. Targets are filtered by the declared component type. Cancel discards all choices.");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto* body = new QWidget;
    auto* form = new QFormLayout(body);
    scroll->setWidget(body);
    layout->addWidget(scroll);
    const auto slots = scriptSlots(*initial);
    const auto entities = world.entities();
    for (std::size_t index = 0; index < slots.size(); ++index) {
        const auto& script = *slots[index];
        for (const auto& entry : script.fields) {
            const auto* reference = std::get_if<ScriptReference>(&entry.second);
            if (!reference) {
                continue;
            }
            auto* selector = new QComboBox;
            Draft draft{index,
                        script.path,
                        entry.first,
                        reference->type,
                        reference->entity,
                        {Entity{}},
                        selector};
            selector->addItem("None");
            int selected = 0;
            for (auto entity : entities) {
                if (!world.has<Transform>(entity) || world.has<TerrainTreeMember>(entity) ||
                    !exportHasComponent(world, entity, reference->type)) {
                    continue;
                }
                const auto* name = world.tryGet<ObjectName>(entity);
                selector->addItem(
                    QString("%1 [%2:%3]")
                        .arg(name ? QString::fromStdString(name->value) : QString("Object"))
                        .arg(entity.index)
                        .arg(entity.generation));
                draft.choices.push_back(entity);
                if (entity == reference->entity) {
                    selected = selector->count() - 1;
                }
            }
            if (reference->entity != Entity{} && selected == 0) {
                selector->addItem("Missing/incompatible — retained unless changed");
                draft.choices.push_back(reference->entity);
                selected = selector->count() - 1;
            }
            selector->setCurrentIndex(selected);
            selector->setToolTip(QString::fromStdString(script.path));
            form->addRow(QString("Script %1 · %2 (%3)")
                             .arg(qulonglong(index + 1))
                             .arg(QString::fromStdString(entry.first),
                                  QString::fromStdString(reference->type)),
                         selector);
            drafts.push_back(std::move(draft));
        }
    }
    if (drafts.empty()) {
        form->addRow(new QLabel(
            "No exported entity-reference fields. Declaration discovery and script attachment editing are not yet ported."));
    }
    auto* status = new QLabel;
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Apply)->setEnabled(!drafts.empty());
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    bool changed = false;
    QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, [&] {
        try {
            const auto* live = world.tryGet<LuauScript>(owner);
            if (!world.alive(owner) || !live) {
                throw std::runtime_error("Selected object's scripts no longer exist");
            }
            // Stage from the current component; preserve all non-reference fields
            // and do not retain pool pointers across the final world.add call.
            auto staged = *live;
            auto destination = scriptSlots(staged);
            bool modified = false;
            for (const auto& draft : drafts) {
                if (draft.slot >= destination.size() ||
                    destination[draft.slot]->path != draft.source) {
                    throw std::runtime_error("Script attachments changed; reopen this dialog");
                }
                auto& fields = destination[draft.slot]->fields;
                const auto found = fields.find(draft.field);
                auto* reference =
                    found == fields.end() ? nullptr : std::get_if<ScriptReference>(&found->second);
                if (!reference || reference->type != draft.type ||
                    reference->entity != draft.original) {
                    throw std::runtime_error(
                        "Script reference declarations/values changed; reopen this dialog");
                }
                const int index = draft.selector->currentIndex();
                if (index < 0 || std::size_t(index) >= draft.choices.size()) {
                    throw std::runtime_error("Invalid reference selection");
                }
                const auto target = draft.choices[std::size_t(index)];
                if (target == draft.original) {
                    continue;
                }
                if (target != Entity{} &&
                    (!world.has<Transform>(target) || world.has<TerrainTreeMember>(target) ||
                     !exportHasComponent(world, target, draft.type))) {
                    throw std::runtime_error(
                        "Chosen target is no longer compatible; choose None or reopen the dialog");
                }
                reference->entity = target;
                modified = true;
            }
            if (modified) {
                world.add(owner, staged);
            }
            changed = modified;
            dialog.accept();
        } catch (const std::exception& error) {
            status->setText("Not applied: " + QString::fromUtf8(error.what()));
        }
    });
    dialog.exec();
    return changed;
}
