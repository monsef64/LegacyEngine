#pragma once
#include "project/input_settings_io.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>

// Combo editors are created only for the cell being edited, not 768 permanent
// lists. Values remain SDL's portable persisted codes, never Qt/native key codes.
class QtBindingDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget*
    createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override {
        auto* combo = new QComboBox(parent);
        combo->addItem("Unassigned", 0);
        for (int code = 1; code < SDL_SCANCODE_COUNT; ++code) {
            combo->addItem(QString::fromStdString(InputBindings::label(code)), code);
        }
        for (int button = 1; button < 9; ++button) {
            const int code = InputState::mouseCode + button;
            combo->addItem(QString::fromStdString(InputBindings::label(code)), code);
        }
        for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button) {
            const int code = InputState::gamepadCode + button;
            combo->addItem(QString::fromStdString(InputBindings::label(code)), code);
        }
        return combo;
    }
    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        auto* combo = static_cast<QComboBox*>(editor);
        combo->setCurrentIndex(combo->findData(index.data(Qt::UserRole).toInt()));
    }
    void setModelData(QWidget* editor,
                      QAbstractItemModel* model,
                      const QModelIndex& index) const override {
        const int code = static_cast<QComboBox*>(editor)->currentData().toInt();
        model->setData(index, QString::fromStdString(InputBindings::label(code)), Qt::DisplayRole);
        model->setData(index, code, Qt::UserRole);
    }
};

inline bool editQtInputBindings(QWidget* parent, const AssetManager& assets) {
    InputBindings::Bindings bindings;
    try {
        bindings = InputBindings::load(assets);
    } catch (const std::exception& error) {
        QMessageBox::warning(parent, "Cannot load input settings", QString::fromUtf8(error.what()));
        return false; // Never replace a malformed existing file with defaults.
    }
    QDialog dialog(parent);
    dialog.setWindowTitle("Project input bindings");
    dialog.resize(850, 550);
    auto* layout = new QVBoxLayout(&dialog);
    auto* help = new QLabel(
        "Each action has three alternative bindings. Edit a name or double-click "
        "a binding to choose a keyboard scancode, mouse button or gamepad button. Unassigned clears "
        "a slot. No key/gamepad capture is performed. Save writes the project sidecar; Cancel "
        "discards this dialog's changes. Play-mode input is not wired in the Qt editor yet.");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* table = new QTableWidget(0, 4);
    table->setHorizontalHeaderLabels({"Action", "Binding 1", "Binding 2", "Binding 3"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    auto* delegate = new QtBindingDelegate(table);
    for (int column = 1; column < 4; ++column) {
        table->setItemDelegateForColumn(column, delegate);
    }
    auto addRow = [table](const std::string& name, const std::array<int, 3>& slots) {
        const int row = table->rowCount();
        table->insertRow(row);
        table->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(name)));
        for (int slot = 0; slot < 3; ++slot) {
            auto* item =
                new QTableWidgetItem(QString::fromStdString(InputBindings::label(slots[slot])));
            item->setData(Qt::UserRole, slots[slot]);
            table->setItem(row, slot + 1, item);
        }
        table->setCurrentCell(row, 0);
    };
    for (const auto& [name, slots] : bindings) {
        addRow(name, slots);
    }
    layout->addWidget(table);
    auto* actions = new QHBoxLayout;
    auto* add = new QPushButton("Add action");
    auto* remove = new QPushButton("Remove selected action");
    auto* clear = new QPushButton("Clear selected binding");
    for (auto* button : {add, remove, clear}) {
        actions->addWidget(button);
    }
    layout->addLayout(actions);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&, table] {
        if (table->rowCount() >= 256) {
            QMessageBox::warning(&dialog, "Input actions", "Maximum 256 input actions");
            return;
        }
        addRow("", {0, 0, 0});
        table->editItem(table->item(table->currentRow(), 0));
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [table] {
        if (table->currentRow() >= 0) {
            table->removeRow(table->currentRow());
        }
    });
    QObject::connect(clear, &QPushButton::clicked, &dialog, [table] {
        const int column = table->currentColumn();
        if (table->currentRow() < 0 || column < 1) {
            return;
        }
        auto* item = table->currentItem();
        item->setData(Qt::UserRole, 0);
        item->setText("Unassigned");
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            InputBindings::Bindings next;
            for (int row = 0; row < table->rowCount(); ++row) {
                const auto name = table->item(row, 0)->text().toStdString();
                if (!InputBindings::validName(name)) {
                    throw std::runtime_error("Action names must be 1–128 UTF-8 bytes without NUL");
                }
                std::array<int, 3> slots{};
                for (int slot = 0; slot < 3; ++slot) {
                    slots[slot] = table->item(row, slot + 1)->data(Qt::UserRole).toInt();
                }
                if (!next.emplace(name, slots).second) {
                    throw std::runtime_error("Duplicate action name");
                }
            }
            InputBindings::save(assets, next);
            dialog.accept();
        } catch (const std::exception& error) {
            QMessageBox::warning(
                &dialog, "Cannot save input bindings", QString::fromUtf8(error.what()));
        }
    });
    return dialog.exec() == QDialog::Accepted;
}
