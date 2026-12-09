#pragma once
#include "assets/assets.hpp"
#include "editor/script_completion.hpp"
#include "project/json_io.hpp"
#include "script_editor_api.hpp"
#include "scripting/luau_exports.hpp"
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextCursor>
#include <QVBoxLayout>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

// Autocomplete for the Qt script editor, reusing the legacy editor's index: the
// engine API (data/luau-api.json), the Luau type definitions and light local
// inference over the text before the cursor. Project scripts contribute their
// exported types and top-level functions exactly as in the legacy Script
// Editor. Nothing here executes project code.
namespace QtScriptCompletion {
inline constexpr std::size_t maxScriptBytes = 64 * 1024;

struct Suggestion {
    std::string text, label;
};

// Shared, immutable once loaded: parsing the API document is not per-keystroke
// work. `error` is non-empty when the embedded API failed to parse.
struct Index {
    Json api = Json::object();
    ScriptCompletion::Types types;
    std::string error; // Non-empty when the embedded API failed to parse.
};
inline const Index& apiIndex() {
    static const Index index = [] {
        Index result;
        try {
            result.api = parseJson(scriptEditorApi, 512 * 1024);
            result.types.load(scriptEditorTypes);
        } catch (const std::exception& e) {
            result.error = e.what();
        }
        return result;
    }();
    return index;
}

// Types and functions exported by the project's own scripts, keyed by file stem.
inline ScriptCompletion::Types projectTypes(const std::filesystem::path& assetRoot) {
    ScriptCompletion::Types types = apiIndex().types; // Engine types come first.
    if (assetRoot.empty()) {
        return types;
    }
    AssetManager assets;
    assets.root = assetRoot;
    static const std::regex identifier("^[A-Za-z_][A-Za-z0-9_]*$");
    static const std::regex function(R"(\bfunction\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)\n]*)\))");
    for (const auto& file : assets.files()) {
        const auto extension = AssetManager::extension(file);
        if (extension != ".luau" && extension != ".lua" && extension != ".ls") {
            continue;
        }
        const auto typeName = std::filesystem::path(file).stem().string();
        if (!std::regex_match(typeName, identifier)) {
            continue;
        }
        std::vector<ScriptCompletion::Member> members;
        try {
            const auto sourcePath = assets.resolve(file);
            if (std::filesystem::file_size(sourcePath) <= maxScriptBytes) {
                std::ifstream input(sourcePath, std::ios::binary);
                const std::string source{std::istreambuf_iterator<char>(input),
                                         std::istreambuf_iterator<char>()};
                std::vector<LegacyExportField> fields;
                syncScriptExports(source, fields);
                for (const auto& field : fields) {
                    members.push_back(
                        {field.name, typeName + "." + field.name + ": " + field.type, field.type});
                }
                for (std::sregex_iterator it(source.begin(), source.end(), function), end;
                     it != end;
                     ++it) {
                    members.push_back({(*it)[1],
                                       typeName + "." + (*it)[1].str() + "(" + (*it)[2].str() + ")",
                                       ""});
                }
            }
        } catch (const std::exception&) {
        }
        types.addProjectType(typeName, std::move(members));
    }
    return types;
}

inline bool asciiIdentifierChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// Suggestions for the text before the cursor (document start up to the caret).
// Empty when there is nothing useful to show.
inline std::vector<Suggestion> complete(const Json& api,
                                        const ScriptCompletion::Types& types,
                                        const std::string& before,
                                        std::string& searchTerm) {
    searchTerm.clear();
    std::vector<Suggestion> result;
    // Code up to the caret on the current line.
    const auto lineStart = before.find_last_of("\n");
    const std::string prefix = lineStart == before.npos ? before : before.substr(lineStart + 1);
    const auto clean = ScriptCompletion::Types::codeOnly(prefix);
    // codeOnly() blanks the interior of strings and comments with spaces, so a
    // blanked character right before the caret means the caret is inside one.
    if (!prefix.empty() && clean.size() == prefix.size() && clean.back() == ' ' &&
        prefix.back() != ' ' && prefix.back() != '\t') {
        return result;
    }
    auto length = prefix.size();
    while (length > 0 && asciiIdentifierChar(prefix[length - 1])) {
        --length;
    }
    searchTerm = prefix.substr(length);
    const std::string receiverText = clean.substr(0, length);

    std::smatch match;
    static const std::regex annotation(R"((?:\blocal\s+|[(,]\s*)\w+\s*:\s*$)");
    const bool typeAnnotation = std::regex_search(receiverText, annotation);
    std::string type;
    bool memberContext = false;
    static const std::regex receiverPattern(R"((\w+(?:\s*[.:]\s*\w+\s*\([^()\n]*\))?)\s*[.:]\s*$)");
    if (!typeAnnotation && std::regex_search(receiverText, match, receiverPattern)) {
        memberContext = true;
        const std::string receiver = match[1];
        const auto variables = types.variables(before);
        type = types.infer(receiver, variables);
        if (type.empty()) {
            for (auto it = api.begin(); it != api.end(); ++it) {
                if (ScriptCompletion::fold(it.key()) == ScriptCompletion::fold(receiver)) {
                    type = it.key();
                    break;
                }
            }
        }
        if (type.empty()) {
            return result; // Unknown receiver: do not invent unrelated members.
        }
    }
    if (!memberContext && searchTerm.empty()) {
        return result; // Only a member lookup shows a list for an empty prefix.
    }
    std::set<std::string> seen;
    auto add = [&](std::string name, std::string label) {
        if (ScriptCompletion::startsWith(name, searchTerm) && seen.insert(name).second) {
            result.push_back({std::move(name), std::move(label)});
        }
    };
    if (memberContext) {
        if (const auto* members = types.members(type)) {
            for (const auto& member : *members) {
                add(member.name, member.signature);
            }
        }
        if (api.contains(type)) {
            for (const auto& item : api[type]) {
                add(item.at("name").get<std::string>(), item.at("signature").get<std::string>());
            }
        }
    } else {
        for (const char* group : {"globals", "callbacks"}) {
            if (api.contains(group)) {
                for (const auto& item : api[group]) {
                    add(item.at("name").get<std::string>(),
                        item.at("signature").get<std::string>());
                }
            }
        }
        for (auto it = api.begin(); it != api.end(); ++it) {
            if (it.key() != "globals" && it.key() != "callbacks") {
                add(it.key(), it.key());
            }
        }
        for (const auto& entry : types.all()) {
            add(entry.first, entry.first);
        }
        for (const auto& variable : types.variables(before)) {
            add(variable.first,
                variable.first + (variable.second.empty() ? "" : ": " + variable.second));
        }
        for (const char* keyword :
             {"and",    "break",    "continue", "do",   "else", "elseif", "end",  "export", "false",
              "for",    "function", "goto",     "if",   "in",   "local",  "nil",  "not",    "or",
              "repeat", "return",   "then",     "true", "type", "until",  "while"}) {
            add(keyword, keyword);
        }
    }
    return result;
}

// The completion list: a non-activating tool window above the editor, so the
// editor keeps focus and the keyboard. The footer shows the highlighted
// entry's signature.
class Popup final : public QFrame {
  public:
    std::function<void(int)> activated;

    explicit Popup(QWidget* parent)
        : QFrame(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFocusPolicy(Qt::NoFocus);
        setObjectName("qtScriptCompletion");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(1, 1, 1, 1);
        layout->setSpacing(0);
        list_ = new QListWidget;
        list_->setObjectName("qtScriptCompletionList");
        list_->setFocusPolicy(Qt::NoFocus);
        list_->setUniformItemSizes(true);
        list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        list_->setSelectionMode(QAbstractItemView::SingleSelection);
        layout->addWidget(list_);
        hint_ = new QLabel;
        hint_->setObjectName("qtScriptCompletionHint");
        layout->addWidget(hint_);
        connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
            const auto* item = list_->item(row);
            hint_->setText(item ? item->data(Qt::UserRole + 1).toString() : QString());
            hint_->setVisible(item && !hint_->text().isEmpty());
        });
        connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
            hide();
            if (activated) {
                activated(list_->row(item));
            }
        });
    }
    void set(const std::vector<Suggestion>& suggestions, const std::string& current) {
        const QSignalBlocker blocker(list_);
        list_->clear();
        int select = 0;
        for (std::size_t i = 0; i < suggestions.size(); ++i) {
            auto* item = new QListWidgetItem(QString::fromStdString(suggestions[i].text), list_);
            item->setData(Qt::UserRole, QString::fromStdString(suggestions[i].text));
            item->setData(Qt::UserRole + 1, QString::fromStdString(suggestions[i].label));
            if (suggestions[i].text == current) {
                select = int(i);
            }
        }
        list_->setCurrentRow(select);
        const auto* item = list_->item(select);
        hint_->setText(item ? item->data(Qt::UserRole + 1).toString() : QString());
        hint_->setVisible(item && !hint_->text().isEmpty());
    }
    void moveCurrent(int delta) {
        if (list_->count() == 0) {
            return;
        }
        int row = list_->currentRow() + delta;
        if (row < 0) {
            row = list_->count() - 1;
        } else if (row >= list_->count()) {
            row = 0;
        }
        list_->setCurrentRow(row);
    }
    std::string currentText() const {
        const auto* item = list_->currentItem();
        return item ? item->data(Qt::UserRole).toString().toStdString() : std::string();
    }
    // Fits the content, capped at ten rows and kept on the screen.
    void present(QPlainTextEdit* editor) {
        const auto cursor = editor->cursorRect();
        const int rows = std::min(list_->count(), 10);
        int contentWidth = 0;
        for (int i = 0; i < list_->count(); ++i) {
            contentWidth = std::max(contentWidth, list_->visualItemRect(list_->item(i)).width());
        }
        const QFontMetrics metrics(list_->font());
        for (int i = 0; i < list_->count(); ++i) {
            contentWidth =
                std::max(contentWidth, metrics.horizontalAdvance(list_->item(i)->text()));
        }
        contentWidth += 2 * list_->frameWidth() + 2 * 6 + 8;
        const int rowHeight = list_->sizeHintForRow(0) > 0 ? list_->sizeHintForRow(0) : 20;
        list_->setFixedHeight(rows * (rowHeight + 2 * 1) + 2 * list_->frameWidth());
        resize(std::clamp(contentWidth, 180, 560),
               rows * (rowHeight + 2) + 2 * frameWidth() + hint_->sizeHint().height() + 2);
        QPoint position = editor->mapToGlobal(QPoint(cursor.left(), cursor.bottom() + 2));
        if (auto* screen = QGuiApplication::screenAt(position)) {
            const auto area = screen->availableGeometry();
            position.setX(std::min(position.x(), area.right() - width() + 1));
            if (position.y() + height() > area.bottom() + 1) {
                position.setY(editor->mapToGlobal(QPoint(cursor.left(), cursor.top() - 2)).y() -
                              height());
            }
            position.setY(std::max(area.top(), position.y()));
        }
        move(position);
        show();
    }
    QListWidget* list_ = nullptr;

  private:
    QLabel* hint_ = nullptr;
};

// Attaches autocomplete to a QPlainTextEdit. The editor keeps its own keyboard
// handling; an event filter only routes the list navigation keys and shows the
// popup again as the caret moves while typing.
class Completer final : public QObject {
  public:
    Completer(QPlainTextEdit* editor, std::filesystem::path assetRoot)
        : QObject(editor), editor_(editor), types_(projectTypes(assetRoot)) {
        popup_ = new Popup(editor);
        popup_->activated = [this](int) { accept(); };
        // Key events reach the editor; mouse and wheel events its viewport.
        editor_->installEventFilter(this);
        editor_->viewport()->installEventFilter(this);
        connect(editor_, &QPlainTextEdit::cursorPositionChanged, this, [this] { update(); });
        for (auto* bar : {editor_->verticalScrollBar(), editor_->horizontalScrollBar()}) {
            connect(bar, &QAbstractSlider::valueChanged, this, [this] {
                if (popup_) {
                    popup_->hide();
                }
            });
        }
    }
    ~Completer() override {
        if (popup_) { // It is a top-level window; never leave it on screen.
            popup_->hide();
        }
    }

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (!popup_ || (watched != editor_ && watched != editor_->viewport())) {
            return QObject::eventFilter(watched, event);
        }
        if (event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (popup_->isVisible()) {
                switch (key->key()) {
                case Qt::Key_Down:
                    popup_->moveCurrent(1);
                    return true;
                case Qt::Key_Up:
                    popup_->moveCurrent(-1);
                    return true;
                case Qt::Key_Return:
                case Qt::Key_Enter:
                case Qt::Key_Tab:
                    accept();
                    return true;
                case Qt::Key_Escape:
                    popup_->hide();
                    return true;
                default:
                    break;
                }
            }
            if (key->text().isEmpty()) {
                switch (key->key()) {
                case Qt::Key_Left:
                case Qt::Key_Right:
                case Qt::Key_Up:
                case Qt::Key_Down:
                case Qt::Key_Home:
                case Qt::Key_End:
                case Qt::Key_PageUp:
                case Qt::Key_PageDown:
                    // Caret moves: do not pop the list up again until the
                    // next character is typed.
                    skip_ = true;
                    popup_->hide();
                    break;
                case Qt::Key_Shift:
                case Qt::Key_Control:
                case Qt::Key_Alt:
                case Qt::Key_Meta:
                    break; // Modifiers alone keep the list.
                default:
                    popup_->hide(); // Commands such as F7 or Ctrl+S.
                }
            } else {
                skip_ = false; // A typed character completes again.
            }
        } else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusOut ||
                   event->type() == QEvent::Wheel) {
            skip_ = true;
            popup_->hide();
        }
        return QObject::eventFilter(watched, event);
    }

  private:
    void update() {
        if (!popup_) {
            return;
        }
        if (skip_) {
            skip_ = false;
            return;
        }
        std::string searchTerm;
        const auto before =
            editor_->toPlainText().left(editor_->textCursor().position()).toStdString();
        const auto& index = apiIndex();
        const auto suggestions = complete(index.api, types_, before, searchTerm);
        const std::string current = popup_->currentText();
        popup_->set(suggestions, current);
        if (suggestions.empty()) {
            popup_->hide();
            return;
        }
        popup_->present(editor_);
    }
    // Replaces the typed prefix with the highlighted entry.
    void accept() {
        const std::string text = popup_->currentText();
        if (text.empty()) {
            return;
        }
        std::string searchTerm;
        const auto before =
            editor_->toPlainText().left(editor_->textCursor().position()).toStdString();
        complete(apiIndex().api, types_, before, searchTerm);
        auto cursor = editor_->textCursor();
        if (searchTerm.size() > std::size_t(cursor.position())) {
            return;
        }
        skip_ = true; // The caret moves; do not reopen for the inserted word.
        cursor.setPosition(cursor.position() - int(searchTerm.size()), QTextCursor::KeepAnchor);
        cursor.insertText(QString::fromStdString(text));
        editor_->setTextCursor(cursor);
    }
    QPlainTextEdit* editor_ = nullptr;
    QPointer<Popup> popup_;
    ScriptCompletion::Types types_;
    bool skip_ = false;
};
} // namespace QtScriptCompletion
