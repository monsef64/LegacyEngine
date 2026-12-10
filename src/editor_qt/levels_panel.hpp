#pragma once
#include "levels/level_system.hpp"
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <functional>
#include <memory>

// The registry is read without decoding/preloading its levels. Only the selected
// scene is handed to the main window's staged document-open path.
class QtLevelsPanel final : public QWidget {
    std::filesystem::path root_;
    std::function<ProjectIO::Meshes()> meshes_;
    QListWidget* list_;
    QLabel* status_;
    std::unique_ptr<LevelSystem> registry_;
    bool loadRegistry() {
        registry_ = std::make_unique<LevelSystem>(meshes_());
        registry_->setRoot(root_);
        if (!registry_->error.empty()) {
            status_->setText(QString::fromStdString(registry_->error));
            return false;
        }
        return true;
    }
    void openSelected() {
        const auto* item = list_->currentItem();
        if (!item || root_.empty()) {
            return;
        }
        AssetManager assets;
        assets.root = root_;
        try {
            if (onOpen) {
                onOpen(QString::fromStdString(
                    assets
                        .resolve(
                            LevelSystem::path(item->data(Qt::UserRole).toString().toStdString()))
                        .u8string()));
            }
        } catch (const std::exception& e) {
            status_->setText(QString::fromUtf8(e.what()));
        }
    }

  public:
    std::function<void(const QString&)> onOpen;
    std::function<void(const QString&)> onMessage;
    explicit QtLevelsPanel(std::function<ProjectIO::Meshes()> meshes, QWidget* parent = nullptr)
        : QWidget(parent), meshes_(std::move(meshes)) {
        auto* layout = new QVBoxLayout(this);
        list_ = new QListWidget;
        list_->setAccessibleName("Levels");
        layout->addWidget(list_);
        status_ = new QLabel("Open a scene/project to browse its level registry.");
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* open = new QPushButton("Open selected level");
        auto* refresh = new QPushButton("Refresh registry");
        auto* start = new QPushButton("Use selected as project start level");
        auto* create = new QPushButton("Create empty level...");
        for (auto* button : {open, refresh, start, create}) {
            layout->addWidget(button);
        }
        connect(open, &QPushButton::clicked, this, [this] { openSelected(); });
        connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
            openSelected();
        });
        connect(refresh, &QPushButton::clicked, this, [this] { refreshLevels(); });
        connect(start, &QPushButton::clicked, this, [this] {
            const auto* selected = list_->currentItem();
            if (!selected || root_.empty()) {
                return;
            }
            const auto name = selected->data(Qt::UserRole).toString();
            if (QMessageBox::question(this,
                                      "Change project start level?",
                                      "Update Levels/levels.json to start with " + name + "?",
                                      QMessageBox::Yes | QMessageBox::Cancel,
                                      QMessageBox::Cancel) != QMessageBox::Yes) {
                return;
            }
            try {
                if (!loadRegistry()) {
                    return;
                }
                registry_->commit(name.toStdString(), true);
                refreshLevels();
                if (onMessage) {
                    onMessage("Changed project start level to " + name);
                }
            } catch (const std::exception& e) {
                status_->setText(QString::fromUtf8(e.what()));
            }
        });
        connect(create, &QPushButton::clicked, this, [this] {
            if (root_.empty()) {
                return;
            }
            bool ok = false;
            const auto name = QInputDialog::getText(
                this, "Create level", "New level name", QLineEdit::Normal, {}, &ok);
            if (!ok || name.isEmpty()) {
                return;
            }
            try {
                if (!loadRegistry()) {
                    return;
                }
                if (!LevelSystem::validName(name.toStdString())) {
                    throw std::runtime_error("Use a valid filename without path separators");
                }
                // Guard case-only duplicates on case-sensitive hosts as well.
                AssetManager assets;
                assets.root = root_;
                const auto target = QString::fromStdString(LevelSystem::path(name.toStdString()));
                for (const auto& path : assets.files()) {
                    if (QString::compare(
                            QString::fromStdString(path), target, Qt::CaseInsensitive) == 0) {
                        throw std::runtime_error("A level with that name already exists");
                    }
                }
                registry_->create(name.toStdString());
                refreshLevels();
                if (onMessage) {
                    onMessage("Created empty level " + name +
                              "; current unsaved scene was not changed.");
                }
            } catch (const std::exception& e) {
                status_->setText(QString::fromUtf8(e.what()));
            }
        });
    }
    void setRoot(std::filesystem::path root) {
        root_ = std::move(root);
        refreshLevels();
    }
    void refreshLevels() {
        list_->clear();
        if (root_.empty()) {
            status_->setText("Open a scene/project first.");
            return;
        }
        try {
            if (!loadRegistry()) {
                return;
            }
            for (const auto& name : registry_->names()) {
                const bool start = name == registry_->current();
                auto* row = new QListWidgetItem(
                    QString::fromStdString(name) + (start ? " (start)" : ""), list_);
                row->setData(Qt::UserRole, QString::fromStdString(name));
                if (start) {
                    auto font = row->font();
                    font.setBold(true);
                    row->setFont(font);
                }
            }
            status_->setText(
                "Opening a level does not change the persisted start level. No other levels are loaded by this panel.");
        } catch (const std::exception& e) {
            status_->setText(QString::fromUtf8(e.what()));
        }
    }
};
