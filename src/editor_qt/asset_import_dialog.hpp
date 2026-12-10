#pragma once
#include "assets/image_import.hpp"
#include "models/model_import.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <deque>
#include <future>
#include <limits>
#include <memory>
#include <mutex>

// Closing is blocked only while the owned worker is publishing files. Never
// detach a filesystem mutation or allow project switching to redirect it.
class QtAssetImportDialog final : public QDialog {
    bool running_ = true;
    struct Progress {
        std::atomic<bool> cancel{false};
        std::mutex mutex;
        std::deque<QString> messages;
        std::string active;
        std::size_t completed = 0;
    };
    std::shared_ptr<Progress> progress_ = std::make_shared<Progress>();
    QLabel* note_ = nullptr;
    QPushButton* cancel_ = nullptr;
    void requestCancel() {
        progress_->cancel.store(true, std::memory_order_relaxed);
        cancel_->setEnabled(false);
        note_->setText(
            "Cancellation requested. Finishing the active item safely; queued items will not start. Completed imports remain in Assets.");
    }

  public:
    struct Result {
        std::string source, imported, error;
    };
    std::vector<Result> results;
    QtAssetImportDialog(QWidget* parent,
                        AssetManager assets,
                        std::string folder,
                        std::vector<std::filesystem::path> sources)
        : QDialog(parent) {
        if (assets.root.empty()) {
            throw std::runtime_error("Open a project before importing");
        }
        const auto destination = assets.resolve(folder);
        if (!std::filesystem::is_directory(destination)) {
            throw std::runtime_error("Import destination must be an existing asset folder");
        }
        setWindowTitle("Import assets");
        resize(750, 430);
        auto* layout = new QVBoxLayout(this);
        auto* note = new QLabel(
            QString(
                "Importing %1 item(s). Destination is fixed for this batch. Original files are preserved; existing destination files are not overwritten. Wait for completion before closing.")
                .arg(qulonglong(sources.size())));
        note_ = note;
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* output = new QPlainTextEdit;
        output->setReadOnly(true);
        layout->addWidget(output);
        if (sources.size() > std::size_t(std::numeric_limits<int>::max())) {
            throw std::runtime_error("Import queue exceeds progress-widget range");
        }
        const auto total = sources.size();
        auto* progressBar = new QProgressBar;
        progressBar->setRange(0, int(total));
        progressBar->setValue(0);
        layout->addWidget(progressBar);
        auto* active = new QLabel("Waiting to start");
        active->setTextFormat(Qt::PlainText);
        active->setWordWrap(true);
        layout->addWidget(active);
        cancel_ = new QPushButton("Cancel queued imports");
        cancel_->setToolTip(
            "Current file/folder finishes; cancellation is checked before each queued item.");
        layout->addWidget(cancel_);
        QObject::connect(cancel_, &QPushButton::clicked, this, [this] { requestCancel(); });
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        buttons->setEnabled(false);
        layout->addWidget(buttons);
        auto pending = std::async(
            std::launch::async,
            [assets, folder, sources = std::move(sources), progress = progress_]() mutable {
                std::vector<Result> completed;
                for (const auto& source : sources) {
                    if (progress->cancel.load(std::memory_order_relaxed)) {
                        break;
                    }
                    {
                        const std::lock_guard<std::mutex> lock(progress->mutex);
                        progress->active = source.u8string();
                    }
                    Result result;
                    result.source = source.u8string();
                    try {
                        const auto extension = AssetManager::extension(source);
                        if (extension == ".gltf" || extension == ".glb" || extension == ".blend") {
                            throw std::runtime_error(
                                "Unsupported model format; use OBJ, FBX, M3D or VOX");
                        }
                        if (std::filesystem::is_directory(source)) {
                            result.imported = assets.import(source, folder);
                        } else if (extension == ".hdr") {
                            result.imported = importHDR(assets, source, folder);
                        } else if (extension == ".png" || extension == ".jpg" ||
                                   extension == ".jpeg" || extension == ".bmp" ||
                                   extension == ".tga") {
                            result.imported = importTexture(assets, source, folder);
                        } else if (importableModel(source)) {
                            result.imported = importModel(assets, source, folder, false);
                        } else {
                            result.imported = assets.import(source, folder);
                        }
                    } catch (const std::exception& error) {
                        result.error = error.what();
                    }
                    {
                        const std::lock_guard<std::mutex> lock(progress->mutex);
                        progress->messages.push_back(
                            QString::fromStdString(result.source) + "\n" +
                            (result.error.empty()
                                 ? "Imported: " + QString::fromStdString(result.imported)
                                 : "Failed: " + QString::fromStdString(result.error)) +
                            "\n");
                        ++progress->completed;
                        progress->active.clear();
                    }
                    completed.push_back(std::move(result));
                }
                return completed;
            });
        QTimer timer;
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QtAssetImportDialog::reject);
        QObject::connect(&timer, &QTimer::timeout, this, [&] {
            std::deque<QString> messages;
            std::string current;
            std::size_t completed = 0;
            {
                const std::lock_guard<std::mutex> lock(progress_->mutex);
                messages.swap(progress_->messages);
                current = progress_->active;
                completed = progress_->completed;
            }
            for (const auto& message : messages) {
                output->appendPlainText(message);
            }
            progressBar->setValue(int(completed));
            active->setText(
                QString("Finished %1 / %2%3")
                    .arg(qulonglong(completed))
                    .arg(qulonglong(total))
                    .arg(current.empty() ? QString{} : " — " + QString::fromStdString(current)));
            if (pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                return;
            }
            timer.stop();
            bool workerFailed = false;
            try {
                results = pending.get();
            } catch (const std::exception& error) {
                workerFailed = true;
                output->appendPlainText("Import worker failed: " + QString::fromUtf8(error.what()));
            }
            // Publishing on the UI thread avoids racing renderer cache revisions.
            // Refresh the captured root even if a later item in the batch failed.
            ++modelAssetRevision; // Unknown batch paths require full-cache invalidation.
            // Drain results that arrived between the progress snapshot and get().
            {
                std::deque<QString> remaining;
                {
                    const std::lock_guard<std::mutex> lock(progress_->mutex);
                    remaining.swap(progress_->messages);
                    completed = progress_->completed;
                }
                for (const auto& message : remaining) {
                    output->appendPlainText(message);
                }
            }
            progressBar->setValue(int(completed));
            active->setText(QString("Finished %1 / %2; %3 not started")
                                .arg(qulonglong(completed))
                                .arg(qulonglong(total))
                                .arg(qulonglong(total - completed)));
            running_ = false;
            cancel_->setEnabled(false);
            buttons->setEnabled(true);
            note->setText(
                workerFailed
                    ? "Import worker failed. Review diagnostics; files published before the failure may remain in Assets."
                : progress_->cancel.load(std::memory_order_relaxed)
                    ? "Cancelled after the active item. Completed imports remain. Asset writes are separate from level undo."
                    : "Batch finished. Successful items remain imported even if another item failed. Asset writes are separate from level undo.");
        });
        timer.start(50);
        exec();
        timer.stop();
    }
    void reject() override {
        if (running_) {
            requestCancel();
        } else {
            QDialog::reject();
        }
    }
};
