#pragma once
#include "assets/assets.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <future>
#include <optional>
#include <set>

namespace QtAssetDependencies {
struct Report {
    std::set<std::string> pathMatches, nameMatches, warnings;
    std::size_t files = 0;
    bool scene = false;
};
// Streaming literal search, not a dependency parser. Basename matches deliberately
// over-report relative references; compressed members and dynamic paths cannot
// be proven absent by this scanner. Never use an empty result as delete approval.
inline Report
scan(const AssetManager& assets, const std::string& target, const std::string& scene) {
    const auto targetPath = assets.resolve(target);
    const bool directory = std::filesystem::is_directory(targetPath);
    if (target.empty() || (!directory && !std::filesystem::is_regular_file(targetPath))) {
        throw std::runtime_error("Choose an existing asset file or folder");
    }
    const auto name = std::filesystem::path(target).filename().generic_string();
    Report report;
    // Folder references are either the folder itself (JSON string value) or a
    // member path; a bare folder basename is too ambiguous to report.
    report.scene = directory ? (scene.find(target + "/") != std::string::npos ||
                                scene.find(target + "\"") != std::string::npos)
                             : (scene.find(target) != std::string::npos ||
                                scene.find(name) != std::string::npos);
    const auto root = std::filesystem::weakly_canonical(assets.root);
    const auto targetFile = targetPath;
    auto inspect = [&](const std::filesystem::directory_entry& entry) {
        const auto path = entry.path();
        const auto relative = path.lexically_relative(root).generic_string();
        if (entry.is_symlink()) {
            report.warnings.insert("Not followed (symlink): " + relative);
            return;
        }
        if (!entry.is_regular_file() || path == targetFile || relative == target + ".import.json") {
            return;
        }
        (void)assets.resolve(relative);
        std::ifstream input(path, std::ios::binary);
        if (!input) {
            throw std::runtime_error("Cannot read asset");
        }
        ++report.files;
        std::array<char, 65536> buffer;
        std::string tail;
        bool pathMatch = false, nameMatch = false;
        const auto retained = directory ? target.size() + 2 : std::max(target.size(), name.size());
        while (input) {
            input.read(buffer.data(), buffer.size());
            const auto count = input.gcount();
            if (count > 0) {
                std::string bytes = tail;
                bytes.append(buffer.data(), std::size_t(count));
                if (directory) {
                    pathMatch |= bytes.find(target + "/") != std::string::npos ||
                                 bytes.find(target + "\"") != std::string::npos;
                } else {
                    pathMatch |= bytes.find(target) != std::string::npos;
                    nameMatch |= bytes.find(name) != std::string::npos;
                }
                tail = bytes.substr(bytes.size() > retained ? bytes.size() - retained : 0);
            }
        }
        if (!input.eof()) {
            throw std::runtime_error("Asset read failed before EOF");
        }
        if (pathMatch) {
            report.pathMatches.insert(relative);
        } else if (nameMatch) {
            report.nameMatches.insert(relative);
        }
    };
    for (auto it = std::filesystem::recursive_directory_iterator(root);
         it != std::filesystem::recursive_directory_iterator();
         ++it) {
        try {
            if (it->is_directory() &&
                (it->path().filename() == ".cache" || it->path().filename() == ".git")) {
                it.disable_recursion_pending();
                continue;
            }
            if (it->is_symlink()) {
                it.disable_recursion_pending();
            }
            inspect(*it);
        } catch (const std::exception& error) {
            report.warnings.insert(it->path().lexically_relative(root).generic_string() + ": " +
                                   error.what());
            it.disable_recursion_pending();
        }
    }
    return report;
}
} // namespace QtAssetDependencies

class QtAssetDependencyDialog final : public QDialog {
    bool running_ = true;

  public:
    std::optional<QtAssetDependencies::Report> result;
    QtAssetDependencyDialog(QWidget* parent,
                            AssetManager assets,
                            std::string target,
                            std::string scene)
        : QDialog(parent) {
        setWindowTitle("Asset reference candidates — read only");
        resize(850, 600);
        auto* layout = new QVBoxLayout(this);
        auto* note = new QLabel(
            "Scanning literal asset paths (folders: their path prefix) and file basenames in the captured committed scene and asset files (unapplied Inspector drafts excluded). Candidate matches are not a complete dependency graph. No files/references are changed.");
        note->setWordWrap(true);
        layout->addWidget(note);
        auto* text = new QPlainTextEdit;
        text->setReadOnly(true);
        layout->addWidget(text);
        auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
        close->setEnabled(false);
        layout->addWidget(close);
        auto future = std::async(std::launch::async, [assets, target, scene] {
            return QtAssetDependencies::scan(assets, target, scene);
        });
        QTimer timer;
        QObject::connect(
            close, &QDialogButtonBox::rejected, this, &QtAssetDependencyDialog::reject);
        QObject::connect(&timer, &QTimer::timeout, this, [&] {
            if (future.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                return;
            }
            timer.stop();
            try {
                result = future.get();
                const auto& report = *result;
                QStringList lines;
                lines << "Target: " + QString::fromStdString(target)
                      << QString("Files scanned: %1").arg(qulonglong(report.files))
                      << (report.scene ? "Open scene: candidate reference found"
                                       : "Open scene: no literal candidate found")
                      << "" << "Full-path candidate matches:";
                for (const auto& item : report.pathMatches) {
                    lines << QString::fromStdString(item);
                }
                lines << "" << "Basename-only candidates (may be unrelated):";
                for (const auto& item : report.nameMatches) {
                    lines << QString::fromStdString(item);
                }
                lines << "" << "Skipped/error paths:";
                for (const auto& item : report.warnings) {
                    lines << QString::fromStdString(item);
                }
                lines
                    << ""
                    << "Limitations: compressed/encoded members, constructed script paths, relative path transformations and files outside Assets may not be detected. Binary literal matches may be false positives. Files can change during scanning. NO MATCHES DOES NOT MEAN SAFE TO DELETE OR RENAME.";
                text->setPlainText(lines.join('\n'));
            } catch (const std::exception& error) {
                text->setPlainText("Scan incomplete: " + QString::fromUtf8(error.what()));
            }
            running_ = false;
            close->setEnabled(true);
        });
        timer.start(50);
        exec();
        timer.stop();
    }
    void reject() override {
        if (!running_) {
            QDialog::reject();
        }
    }
};
