#pragma once
#include "project/game_export.hpp"
#include "project/json_io.hpp"
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <filesystem>
#include <functional>
#include <future>
#include <string>

// Native game export. The engine builds into a private sibling directory and
// never overwrites an existing output; this dialog mirrors the legacy window's
// settings file (Settings/Export.json) so both editors share one configuration.
class QtGameExportDialog final : public QDialog {
  public:
    QtGameExportDialog(QWidget* parent,
                       AssetManager assets,
                       std::filesystem::path projectRoot,
                       std::string currentLevel,
                       std::function<std::string(const std::string&)> encodeScene)
        : QDialog(parent), assets_(std::move(assets)), root_(std::move(projectRoot)),
          currentLevel_(std::move(currentLevel)), encode_(std::move(encodeScene)) {
        setWindowTitle("Export game");
        resize(680, 560);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        name_ = new QLineEdit;
        company_ = new QLineEdit;
        version_ = new QLineEdit("1.0.0");
        description_ = new QLineEdit;
        copyright_ = new QLineEdit;
        form->addRow("Game name", name_);
        form->addRow("Company", company_);
        form->addRow("Version", version_);
        form->addRow("Description", description_);
        form->addRow("Copyright", copyright_);
        auto* iconRow = new QHBoxLayout;
        icon_ = new QLineEdit;
        auto* chooseIcon = new QPushButton("Choose…");
        iconRow->addWidget(icon_, 1);
        iconRow->addWidget(chooseIcon);
        form->addRow("Icon", iconRow);
        auto* outputRow = new QHBoxLayout;
        output_ = new QLineEdit;
        auto* chooseOutput = new QPushButton("Choose…");
        outputRow->addWidget(output_, 1);
        outputRow->addWidget(chooseOutput);
        form->addRow("Output folder", outputRow);
        auto* playerRow = new QHBoxLayout;
        player_ = new QLineEdit;
        auto* choosePlayer = new QPushButton("Choose…");
        auto* localPlayer = new QPushButton("Use installed player");
        playerRow->addWidget(player_, 1);
        playerRow->addWidget(choosePlayer);
        playerRow->addWidget(localPlayer);
        form->addRow("Player template", playerRow);
        level_ = new QLineEdit(QString::fromStdString(currentLevel_));
        level_->setPlaceholderText("Leave empty to export the open level");
        form->addRow("Start level", level_);
        chunk_ = new QSpinBox;
        chunk_->setRange(1, 64);
        chunk_->setValue(1);
        chunk_->setSuffix(" MiB");
        form->addRow("Archive chunk size", chunk_);
        debug_ = new QCheckBox("Debug mode");
        form->addRow(debug_);
        layout->addLayout(form);
        progress_ = new QProgressBar;
        progress_->setRange(0, 1);
        progress_->setValue(0);
        progress_->hide();
        layout->addWidget(progress_);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QDialogButtonBox;
        auto* exportButton = buttons->addButton("Export", QDialogButtonBox::ActionRole);
        buttons->addButton(QDialogButtonBox::Close);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(exportButton, &QPushButton::clicked, this, [this] { startExport(); });
        connect(chooseIcon, &QPushButton::clicked, this, [this] {
            const auto chosen =
                QFileDialog::getOpenFileName(this,
                                             "Choose game icon",
                                             QString::fromStdString(root_.u8string()),
                                             "Images (*.png *.jpg *.jpeg *.bmp)");
            if (!chosen.isEmpty()) {
                icon_->setText(chosen);
            }
        });
        connect(chooseOutput, &QPushButton::clicked, this, [this] {
            const auto chosen = QFileDialog::getExistingDirectory(
                this, "Choose output folder", QString::fromStdString(root_.u8string()));
            if (!chosen.isEmpty()) {
                output_->setText(chosen);
            }
        });
        connect(choosePlayer, &QPushButton::clicked, this, [this] {
            const auto chosen =
                QFileDialog::getOpenFileName(this,
                                             "Choose LegacyPlayer template",
                                             QString::fromStdString(root_.u8string()),
                                             "Executable (*.exe *)");
            if (!chosen.isEmpty()) {
                player_->setText(chosen);
            }
        });
        connect(localPlayer, &QPushButton::clicked, this, [this] {
            auto executable = QCoreApplication::applicationDirPath();
#ifdef _WIN32
            executable += "/LegacyPlayer.exe";
#else
            executable += "/LegacyPlayer";
#endif
            player_->setText(executable);
        });
        timer_ = new QTimer(this);
        connect(timer_, &QTimer::timeout, this, [this] { pollExport(); });
        loadSettings();
    }

  private:
    AssetManager assets_;
    std::filesystem::path root_;
    std::string currentLevel_;
    std::function<std::string(const std::string&)> encode_;
    std::future<std::string> job_;
    QLineEdit *name_ = nullptr, *company_ = nullptr, *version_ = nullptr, *description_ = nullptr,
              *copyright_ = nullptr, *icon_ = nullptr, *output_ = nullptr, *player_ = nullptr,
              *level_ = nullptr;
    QSpinBox* chunk_ = nullptr;
    QCheckBox* debug_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QLabel* status_ = nullptr;
    QTimer* timer_ = nullptr;
    std::filesystem::path settingsFile() const {
        return (root_.filename() == "Assets" ? root_.parent_path() : root_) / "Settings" /
               "Export.json";
    }
    void loadSettings() {
        try {
            const auto file = settingsFile();
            if (!std::filesystem::is_regular_file(file)) {
                return;
            }
            const auto document = readJsonFile(file, 256 * 1024);
            name_->setText(QString::fromStdString(document.value("name", std::string{})));
            company_->setText(QString::fromStdString(document.value("company", std::string{})));
            version_->setText(
                QString::fromStdString(document.value("gameVersion", std::string{"1.0.0"})));
            description_->setText(
                QString::fromStdString(document.value("description", std::string{})));
            copyright_->setText(QString::fromStdString(document.value("copyright", std::string{})));
            icon_->setText(QString::fromStdString(document.value("icon", std::string{})));
            output_->setText(QString::fromStdString(document.value("output", std::string{})));
            level_->setText(QString::fromStdString(document.value("startScene", currentLevel_)));
            chunk_->setValue(int(document.value("chunkMiB", 1)));
            debug_->setChecked(document.value("debugMode", false));
            status_->setText("Loaded export settings from " +
                             QString::fromStdString(file.filename().u8string()));
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void saveSettings() {
        try {
            writeJsonFile(settingsFile(),
                          {{"version", 1},
                           {"name", name_->text().toStdString()},
                           {"company", company_->text().toStdString()},
                           {"gameVersion", version_->text().toStdString()},
                           {"description", description_->text().toStdString()},
                           {"copyright", copyright_->text().toStdString()},
                           {"icon", icon_->text().toStdString()},
                           {"output", output_->text().toStdString()},
                           {"startScene", level_->text().toStdString()},
                           {"chunkMiB", chunk_->value()},
                           {"debugMode", debug_->isChecked()}});
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void startExport() {
        if (job_.valid()) {
            return;
        }
        try {
            GameExport::Settings settings;
            settings.name = name_->text().toStdString();
            settings.company = company_->text().toStdString();
            settings.version = version_->text().toStdString();
            settings.description = description_->text().toStdString();
            settings.copyright = copyright_->text().toStdString();
            settings.icon = icon_->text().toStdString();
            settings.output = output_->text().toStdString();
            settings.player = player_->text().toStdString();
            settings.chunkMiB = unsigned(chunk_->value());
            settings.debugMode = debug_->isChecked();
            settings.startLevel = level_->text().trimmed().toStdString();
            if (settings.startLevel.empty()) {
                settings.startLevel = currentLevel_;
            }
            GameExport::validate(settings);
            const std::string scene = encode_(settings.startLevel);
            const auto engineData =
                std::filesystem::path(QCoreApplication::applicationDirPath().toStdString()) /
                "data";
            const auto assets = assets_;
            job_ = std::async(std::launch::async, [settings, assets, scene, engineData] {
                GameExport::build(settings, assets, scene, engineData);
                return "Exported to " + settings.output;
            });
            progress_->setRange(0, 0);
            progress_->show();
            status_->setText("Exporting…");
            timer_->start(120);
            saveSettings();
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void pollExport() {
        if (!job_.valid() || job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        timer_->stop();
        progress_->setRange(0, 1);
        progress_->setValue(1);
        try {
            status_->setText(QString::fromUtf8(job_.get().c_str()));
        } catch (const GameExport::PathConflicts& conflict) {
            QString text = QString::fromUtf8(conflict.what());
            for (const auto& file : conflict.files) {
                text += "\n" + QString::fromStdString(file.path);
            }
            status_->setText(text);
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
};
