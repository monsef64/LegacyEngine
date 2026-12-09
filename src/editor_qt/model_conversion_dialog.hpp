#pragma once
#include "assets/assets.hpp"
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QVBoxLayout>

// Own the converter until exit; no shell command or detached child process.
class QtModelConversionDialog final : public QDialog {
    bool running_ = true;

  public:
    QtModelConversionDialog(QWidget* parent,
                            const AssetManager& assets,
                            const std::string& source,
                            const std::string& output)
        : QDialog(parent) {
        const auto input = assets.resolve(source);
        const auto destination = assets.resolve(output);
        if (!sourceModelAsset(source) || !std::filesystem::is_regular_file(input) ||
            std::filesystem::is_symlink(input)) {
            throw std::runtime_error("Choose an OBJ, FBX, M3D or VOX source file");
        }
        if (AssetManager::extension(destination) != ".lemesh" ||
            std::filesystem::exists(destination)) {
            throw std::runtime_error(
                "Choose a new .lemesh output path (existing files are never replaced)");
        }
        setWindowTitle("Convert model — explicit offline cook");
        resize(760, 420);
        auto* layout = new QVBoxLayout(this);
        auto* state = new QLabel(
            "Converting in a separate process. The source remains unchanged. Wait for the converter to exit before closing.");
        state->setWordWrap(true);
        layout->addWidget(state);
        auto* log = new QPlainTextEdit;
        log->setReadOnly(true);
        layout->addWidget(log);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->setEnabled(false);
        layout->addWidget(buttons);
        QProcess process;
        process.setProgram(QCoreApplication::applicationFilePath());
        process.setArguments({"--convert-model",
                              QString::fromStdString(input.u8string()),
                              QString::fromStdString(destination.u8string())});
        process.setProcessChannelMode(QProcess::MergedChannels);
        QString diagnostics;
        auto drain = [&] {
            diagnostics += QString::fromUtf8(process.readAllStandardOutput());
            // Converter text is diagnostic data only. Strip terminal controls
            // and retain a bounded display tail, draining the pipe continuously.
            for (auto& character : diagnostics) {
                if ((character.unicode() < 32 && character != '\n' && character != '\t') ||
                    character.unicode() == 127) {
                    character = ' ';
                }
            }
            if (diagnostics.size() > 16384) {
                diagnostics = diagnostics.right(16384);
            }
            log->setPlainText(diagnostics);
        };
        QObject::connect(&process, &QProcess::readyReadStandardOutput, this, drain);
        QObject::connect(
            &process,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [&](int code, QProcess::ExitStatus status) {
                drain();
                running_ = false;
                buttons->setEnabled(true);
                std::error_code fileError;
                if (code == 0 && status == QProcess::NormalExit &&
                    std::filesystem::is_regular_file(destination, fileError) && !fileError) {
                    ++modelAssetRevision;
                    state->setText(
                        "Conversion finished. New asset: " + QString::fromStdString(output) +
                        ". Separate from scene undo; no automatic scene placement.");
                } else {
                    state->setText(
                        "Conversion failed. Review diagnostics below. Original source was not changed.");
                }
            });
        QObject::connect(
            &process, &QProcess::errorOccurred, this, [&](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart) {
                    return;
                }
                running_ = false;
                buttons->setEnabled(true);
                state->setText("Cannot launch converter: " + process.errorString());
            });
        QObject::connect(
            buttons, &QDialogButtonBox::rejected, this, &QtModelConversionDialog::reject);
        process.start();
        exec();
    }
    void reject() override {
        if (!running_) {
            QDialog::reject();
        }
    }
};
