#pragma once
#include "editor_qt/script_completion.hpp"
#include "scripting/luau_runtime.hpp"
#include <QColor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextCursor>
#include <QVBoxLayout>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

// Native Luau script editor. Scripts are plain project assets: the editor loads
// the file, checks it with the engine's compiler diagnostics and saves it back
// atomically. Changes apply the next time Play starts.
class QtScriptEditor final : public QDialog {
  public:
    QtScriptEditor(QWidget* parent, std::filesystem::path assetRoot, std::filesystem::path file)
        : QDialog(parent), assetRoot_(std::move(assetRoot)), file_(std::move(file)) {
        setWindowTitle("Luau script — " + QString::fromStdString(file_.filename().u8string()));
        resize(860, 620);
        auto* layout = new QVBoxLayout(this);
        auto* bar = new QHBoxLayout;
        auto* checkButton = new QPushButton("Check (F7)");
        auto* saveButton = new QPushButton("Save (Ctrl+S)");
        auto* reloadButton = new QPushButton("Reload");
        bar->addWidget(checkButton);
        bar->addWidget(saveButton);
        bar->addWidget(reloadButton);
        bar->addStretch();
        layout->addLayout(bar);
        auto* splitter = new QSplitter(Qt::Vertical);
        editor_ = new QPlainTextEdit;
        const QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        editor_->setFont(font);
        editor_->setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(' '));
        editor_->setLineWrapMode(QPlainTextEdit::NoWrap);
        // Autocomplete: engine API, Luau definitions, project script exports.
        new QtScriptCompletion::Completer(editor_, assetRoot_);
        diagnostics_ = new QListWidget;
        splitter->addWidget(editor_);
        splitter->addWidget(diagnostics_);
        splitter->setSizes({430, 130});
        layout->addWidget(splitter, 1);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(checkButton, &QPushButton::clicked, this, [this] { check(); });
        connect(saveButton, &QPushButton::clicked, this, [this] { save(); });
        connect(reloadButton, &QPushButton::clicked, this, [this] { load(); });
        connect(diagnostics_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
            const int row = std::max(0, item->data(Qt::UserRole).toInt() - 1);
            auto cursor = editor_->textCursor();
            cursor.movePosition(QTextCursor::Start);
            cursor.movePosition(QTextCursor::Down, QTextCursor::MoveAnchor, row);
            editor_->setTextCursor(cursor);
            editor_->setFocus();
        });
        auto* checkShortcut = new QShortcut(QKeySequence("F7"), this);
        connect(checkShortcut, &QShortcut::activated, this, [this] { check(); });
        auto* saveShortcut = new QShortcut(QKeySequence::Save, this);
        connect(saveShortcut, &QShortcut::activated, this, [this] { save(); });
        load();
    }

  private:
    std::filesystem::path assetRoot_, file_;
    QPlainTextEdit* editor_ = nullptr;
    QListWidget* diagnostics_ = nullptr;
    QLabel* status_ = nullptr;
    void load() {
        try {
            std::ifstream stream(file_, std::ios::binary);
            if (!stream) {
                throw std::runtime_error("Cannot open script");
            }
            const std::string text{std::istreambuf_iterator<char>(stream),
                                   std::istreambuf_iterator<char>()};
            const QSignalBlocker blocker(editor_);
            editor_->setPlainText(QString::fromUtf8(text));
            status_->setText("Editing " + QString::fromStdString(file_.filename().u8string()) +
                             " — saved changes apply the next time Play starts.");
            check();
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void save() {
        QSaveFile out(QString::fromStdString(file_.string()));
        if (!out.open(QIODevice::WriteOnly)) {
            status_->setText("Cannot save script: the file is not writable.");
            return;
        }
        out.write(editor_->toPlainText().toUtf8());
        if (!out.commit()) {
            status_->setText("Cannot save script: the file is not writable.");
            return;
        }
        status_->setText("Saved " + QString::fromStdString(file_.filename().u8string()) +
                         " — changes apply the next time Play starts.");
        check();
    }
    void check() {
        diagnostics_->clear();
        std::vector<LuauRuntime::Diagnostic> issues;
        try {
            issues = LuauRuntime::checkSource(editor_->toPlainText().toStdString());
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
            return;
        }
        for (const auto& issue : issues) {
            auto* item = new QListWidgetItem(QString("%1:%2  %3")
                                                 .arg(issue.row)
                                                 .arg(issue.column)
                                                 .arg(QString::fromStdString(issue.message)),
                                             diagnostics_);
            item->setData(Qt::UserRole, issue.row);
            item->setForeground(issue.severity == 0 ? QColor(205, 70, 60) : QColor(215, 160, 45));
        }
        status_->setText(issues.empty()
                             ? "No syntax errors."
                             : QString("%1 diagnostic(s) — double-click one to jump to its line.")
                                   .arg(issues.size()));
    }
};
