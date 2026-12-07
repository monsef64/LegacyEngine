#pragma once
#include "TextEditor.h"
#include "editor/asset_icons.hpp"
#include "editor/editor_layout.hpp"
#include "editor/editor_theme.hpp"
#include "editor/script_completion.hpp"
#include "script_editor_api.hpp"
#include "scripting/lua_runtime.hpp"
#include <chrono>
#include <fstream>
#include <future>
#include <map>
#include <regex>
#include <set>

// Authoring only: compile unsaved buffers, never initialize/execute project code.
class ScriptEditor {
    struct Document {
        unsigned id = 0, revision = 0;
        std::filesystem::path path;
        std::string saved;
        TextEditor editor;
        bool dirty = false, needsCheck = true;
        double changedAt = 0;
        float diagnosticsExtraHeight = 0;
        std::vector<LuaRuntime::Diagnostic> diagnostics;
    };
    struct Result {
        unsigned id, revision;
        std::vector<LuaRuntime::Diagnostic> diagnostics;
    };
    std::vector<std::unique_ptr<Document>> documents;
    std::future<Result> checking;
    Json api = Json::object();
    ScriptCompletion::Types completionTypes;
    unsigned nextId = 0, selectId = 0, closeId = 0;
    bool& visible = panelOpen[3];
    bool exitDialog = false, exitReady = false;
    std::string error;
    static constexpr std::size_t maxBytes = 64 * 1024;
    struct ScriptFolder {
        std::map<std::string, ScriptFolder> folders;
        std::vector<std::string> files;
    };
    ScriptFolder scriptTree;
    std::filesystem::path browserRoot;
    double browserRefreshAt = -10;
    void drawScriptBrowser(const AssetManager& assets) {
        ImGui::TextUnformatted("Scripts");
        ImGui::SameLine();
        const bool refresh = ImGui::SmallButton("Refresh");
        if (refresh || browserRoot != assets.root || ImGui::GetTime() - browserRefreshAt > 2) {
            scriptTree = {};
            browserRoot = assets.root;
            browserRefreshAt = ImGui::GetTime();
            try {
                for (const auto& file : assets.files()) {
                    const auto ext = AssetManager::extension(file);
                    if (ext != ".luau" && ext != ".lua" && ext != ".ls") {
                        continue;
                    }
                    auto* folder = &scriptTree;
                    const std::filesystem::path path(file);
                    for (const auto& part : path.parent_path()) {
                        folder = &folder->folders[part.string()];
                    }
                    folder->files.push_back(file);
                }
            } catch (const std::exception& e) {
                error = e.what();
            }
        }
        ImGui::TextDisabled("%s", assets.root.filename().string().c_str());
        auto drawFolder = [&](auto&& drawFolder, const ScriptFolder& folder) -> void {
            for (const auto& [name, child] : folder.folders) {
                if (ImGui::TreeNode((std::string(assetIcon(name, true)) + "  " + name).c_str())) {
                    drawFolder(drawFolder, child);
                    ImGui::TreePop();
                }
            }
            for (const auto& file : folder.files) {
                ImGui::PushID(file.c_str());
                if (ImGui::Selectable((std::string(assetIcon(file)) + "  " +
                                       std::filesystem::path(file).filename().string())
                                          .c_str())) {
                    try {
                        open(assets.resolve(file));
                    } catch (const std::exception& e) {
                        error = e.what();
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", file.c_str());
                }
                ImGui::PopID();
            }
        };
        drawFolder(drawFolder, scriptTree);
        if (scriptTree.folders.empty() && scriptTree.files.empty()) {
            ImGui::TextDisabled("No scripts in this project");
        }
    }
    void complete(Document& doc, TextEditor::AutoCompleteState& state) {
        state.suggestions.clear();
        state.labels.clear();
        if (state.inComment || state.inString) {
            return;
        }
        auto cursor = state.searchTermStart;
        std::string prefix = doc.editor.GetSectionText({cursor.line, 0}, cursor);
        const auto before =
            ScriptCompletion::Types::codeOnly(doc.editor.GetSectionText({0, 0}, cursor));
        const auto variables = completionTypes.variables(before);
        std::string type;
        bool memberContext = false;
        std::smatch match;
        static const std::regex receiverPattern(
            R"((\w+(?:\s*[.:]\s*\w+\s*\([^()\n]*\))?)\s*[.:]\s*$)");
        const auto cleanPrefix = ScriptCompletion::Types::codeOnly(prefix);
        if (std::regex_search(cleanPrefix, match, receiverPattern)) {
            memberContext = true;
            const std::string receiver = match[1];
            type = completionTypes.infer(receiver, variables);
            if (type.empty()) {
                for (auto it = api.begin(); it != api.end(); ++it) {
                    if (ScriptCompletion::fold(it.key()) == ScriptCompletion::fold(receiver)) {
                        type = it.key();
                        break;
                    }
                }
            }
            if (type.empty()) {
                return; // Unknown receiver: do not invent unrelated global members.
            }
        }
        std::set<std::string> seen;
        auto append = [&](const Json& items) {
            for (const auto& item : items) {
                auto name = item.at("name").get<std::string>();
                if (!ScriptCompletion::startsWith(name, state.searchTerm) ||
                    !seen.insert(name).second) {
                    continue;
                }
                state.suggestions.push_back(name);
                state.labels.push_back(item.at("signature").get<std::string>());
            }
        };
        if (memberContext) {
            if (const auto* members = completionTypes.members(type)) {
                for (const auto& member : *members) {
                    if (ScriptCompletion::startsWith(member.name, state.searchTerm) &&
                        seen.insert(member.name).second) {
                        state.suggestions.push_back(member.name);
                        state.labels.push_back(member.signature);
                    }
                }
            }
            if (api.contains(type)) {
                append(api[type]);
            }
        } else {
            append(api["globals"]);
            append(api["callbacks"]);
            for (auto it = api.begin(); it != api.end(); ++it) {
                if (it.key() != "globals" && it.key() != "callbacks" &&
                    ScriptCompletion::startsWith(it.key(), state.searchTerm) &&
                    seen.insert(it.key()).second) {
                    state.suggestions.push_back(it.key());
                    state.labels.push_back(it.key());
                }
            }
            for (const auto& entry : completionTypes.all()) {
                if (ScriptCompletion::startsWith(entry.first, state.searchTerm) &&
                    seen.insert(entry.first).second) {
                    state.suggestions.push_back(entry.first);
                    state.labels.push_back(entry.first);
                }
            }
            for (const auto& variable : variables) {
                if (ScriptCompletion::startsWith(variable.first, state.searchTerm) &&
                    seen.insert(variable.first).second) {
                    state.suggestions.push_back(variable.first);
                    state.labels.push_back(variable.first +
                                           (variable.second.empty() ? "" : ": " + variable.second));
                }
            }
            if (state.language) {
                for (const auto& word : state.language->keywords) {
                    if (ScriptCompletion::startsWith(word, state.searchTerm) &&
                        seen.insert(word).second) {
                        state.suggestions.push_back(word);
                        state.labels.push_back(word);
                    }
                }
            }
        }
    }
    bool save(Document& doc) {
        try {
            const auto text = doc.editor.GetText();
            if (text.size() > maxBytes) {
                throw std::runtime_error("Script exceeds the 64 KiB runtime limit");
            }
            if (std::filesystem::file_size(doc.path) > maxBytes) {
                throw std::runtime_error(
                    "File changed externally beyond the script size limit; save cancelled");
            }
            std::ifstream current(doc.path, std::ios::binary);
            if (!current) {
                throw std::runtime_error("Script was moved or deleted; save cancelled");
            }
            std::string disk{std::istreambuf_iterator<char>(current), {}};
            if (disk != doc.saved) {
                throw std::runtime_error(
                    "File changed outside the editor. Copy your edits, close/discard this tab and reopen before saving");
            }
            auto temporary = doc.path;
            temporary += ".editor-tmp";
            auto backup = doc.path;
            backup += ".editor-backup";
            if (std::filesystem::exists(temporary) || std::filesystem::exists(backup)) {
                throw std::runtime_error(
                    "Recovery file exists beside the script; resolve it before saving");
            }
            {
                std::ofstream out(temporary, std::ios::binary);
                out.write(text.data(), std::streamsize(text.size()));
                out.close();
                if (!out) {
                    std::filesystem::remove(temporary);
                    throw std::runtime_error("Cannot write script");
                }
            }
            std::filesystem::rename(doc.path, backup);
            try {
                std::filesystem::rename(temporary, doc.path);
            } catch (...) {
                std::error_code ec;
                std::filesystem::rename(backup, doc.path, ec);
                std::filesystem::remove(temporary, ec);
                throw;
            }
            doc.saved = text;
            doc.dirty = false;
            std::error_code ec;
            std::filesystem::remove(backup, ec);
            return true;
        } catch (const std::exception& e) {
            error = e.what();
            return false;
        }
    }
    bool saveAll() {
        for (auto& doc : documents) {
            if (doc->dirty && !save(*doc)) {
                return false;
            }
        }
        return true;
    }

  public:
    ScriptEditor() {
        try {
            api = parseJson(scriptEditorApi, 512 * 1024);
            completionTypes.load(parseJson(scriptEditorTypes, 512 * 1024));
        } catch (const std::exception& e) {
            error = e.what();
        }
    }
    void open(const std::filesystem::path& path) {
        try {
            const auto canonical = std::filesystem::canonical(path);
            for (const auto& doc : documents) {
                if (doc->path == canonical) {
                    selectId = doc->id;
                    visible = true;
                    return;
                }
            }
            if (documents.size() >= 16) {
                throw std::runtime_error("Close a script before opening more (16 tab limit)");
            }
            if ((AssetManager::extension(canonical) != ".luau" &&
                 AssetManager::extension(canonical) != ".lua" &&
                 AssetManager::extension(canonical) != ".ls") ||
                std::filesystem::file_size(canonical) > maxBytes) {
                throw std::runtime_error("Select a Lua asset of at most 64 KiB");
            }
            auto doc = std::make_unique<Document>();
            doc->path = canonical;
            doc->id = ++nextId;
            std::ifstream in(canonical, std::ios::binary);
            if (!in) {
                throw std::runtime_error("Cannot read script");
            }
            doc->saved = {std::istreambuf_iterator<char>(in), {}};
            doc->editor.SetLanguage(TextEditor::LookupLanguage("Lua"));
            doc->editor.SetTabSize(4);
            doc->editor.SetInsertSpacesOnTabs(true);
            doc->editor.SetAutoIndentEnabled(true);
            doc->editor.SetCompletePairedGlyphs(true);
            doc->editor.SetShowLineNumbersEnabled(true);
            doc->editor.SetLineFoldingEnabled(true);
            doc->editor.SetText(doc->saved);
            auto* pointer = doc.get();
            doc->editor.SetChangeCallback([pointer] {
                pointer->dirty = pointer->editor.GetText() != pointer->saved;
                ++pointer->revision;
                pointer->needsCheck = true;
                pointer->changedAt = ImGui::GetTime();
                pointer->diagnostics.clear();
                pointer->editor.ClearMarkers();
            });
            TextEditor::AutoCompleteConfig completion;
            completion.triggerCodePoints = ".:";
            completion.callback = [this, pointer](TextEditor::AutoCompleteState& state) {
                complete(*pointer, state);
            };
            doc->editor.SetAutoCompleteConfig(&completion);
            selectId = doc->id;
            documents.push_back(std::move(doc));
            visible = true;
        } catch (const std::exception& e) {
            error = e.what();
            visible = true;
        }
    }
    bool hasUnsaved() const {
        for (const auto& doc : documents) {
            if (doc->dirty) {
                return true;
            }
        }
        return false;
    }
    void guardExit(bool& requested) {
        if (requested && hasUnsaved()) {
            requested = false;
            exitDialog = true;
            visible = true;
        }
    }
    bool takeExit() {
        bool result = exitReady;
        exitReady = false;
        return result;
    }
    void show() {
        visible = true;
    }
    void draw(const AssetManager& assets) {
        if (checking.valid() &&
            checking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto result = checking.get();
                for (auto& doc : documents) {
                    if (doc->id == result.id && doc->revision == result.revision) {
                        doc->diagnostics = std::move(result.diagnostics);
                        doc->editor.ClearMarkers();
                        for (const auto& d : doc->diagnostics) {
                            doc->editor.AddMarker(std::size_t(std::max(1, d.row) - 1),
                                                  d.severity == 0 ? IM_COL32(255, 100, 100, 255)
                                                                  : IM_COL32(255, 210, 90, 255),
                                                  0,
                                                  d.message,
                                                  d.message);
                        }
                    }
                }
            } catch (const std::exception& e) {
                error = e.what();
            }
        }
        for (auto& doc : documents) {
            if (!checking.valid() && doc->needsCheck && ImGui::GetTime() - doc->changedAt > .6) {
                auto source = doc->editor.GetText();
                doc->needsCheck = false;
                const auto id = doc->id, revision = doc->revision;
                checking =
                    std::async(std::launch::async, [id, revision, source = std::move(source)] {
                        return Result{id, revision, LuaRuntime::checkSourceOnWorker(source)};
                    });
                break;
            }
        }
        if (visible) {
            ImGui::SetNextWindowSize({960, 700}, ImGuiCond_FirstUseEver);
            if (ImGui::Begin("Script Editor", &visible, ImGuiWindowFlags_MenuBar)) {
                if (!error.empty()) {
                    ImGui::TextWrapped("%s", error.c_str());
                    if (ImGui::SmallButton("Dismiss")) {
                        error.clear();
                    }
                }
                ImGui::BeginChild(
                    "Script files", {200, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
                drawScriptBrowser(assets);
                ImGui::EndChild();
                ImGui::SameLine();
                ImGui::BeginChild("Script documents", {0, 0});
                if (documents.empty()) {
                    ImGui::TextDisabled(
                        "Select a script on the left. Ctrl+S saves; Ctrl+Space completes; Ctrl+F finds.");
                }
                if (ImGui::BeginTabBar("Scripts")) {
                    for (auto& doc : documents) {
                        bool keep = true;
                        const std::string title =
                            doc->path.filename().string() + "###script" + std::to_string(doc->id);
                        ImGuiTabItemFlags flags =
                            doc->dirty ? ImGuiTabItemFlags_UnsavedDocument : ImGuiTabItemFlags_None;
                        if (selectId == doc->id) {
                            flags |= ImGuiTabItemFlags_SetSelected;
                            selectId = 0;
                        }
                        if (ImGui::BeginTabItem(title.c_str(), &keep, flags)) {
                            ImGui::TextDisabled("%s", doc->path.string().c_str());
                            if (ImGui::Button("Save") ||
                                (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                                 ImGui::GetIO().KeyCtrl &&
                                 ImGui::IsKeyPressed(ImGuiKey_S, false))) {
                                save(*doc);
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Undo")) {
                                doc->editor.Undo();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Redo")) {
                                doc->editor.Redo();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Find / Replace")) {
                                doc->editor.OpenFindReplaceWindow();
                            }
                            ImGui::SameLine();
                            if (ImGui::Button("Check")) {
                                doc->needsCheck = true;
                                doc->changedAt = 0;
                            }
                            ImGui::SameLine();
                            ImGui::TextDisabled("%s",
                                                doc->needsCheck || checking.valid() ? "Checking…"
                                                : doc->diagnostics.empty()          ? "Compile OK"
                                                                           : "See diagnostics");
                            const float availableHeight = ImGui::GetContentRegionAvail().y;
                            const float dividerHeight = 5.f;
                            const float gap = ImGui::GetStyle().ItemSpacing.y;
                            const float oneLine = ImGui::GetTextLineHeightWithSpacing() +
                                                  2 * ImGui::GetStyle().WindowPadding.y + 2;
                            const float maximumErrors =
                                std::max(oneLine, availableHeight - 60.f - dividerHeight - gap * 2);
                            const float errorsHeight = std::clamp(
                                oneLine + doc->diagnosticsExtraHeight, oneLine, maximumErrors);
                            const float sourceHeight = std::max(
                                1.f, availableHeight - errorsHeight - dividerHeight - gap * 2);
                            ImGui::BeginChild(
                                "Source area", {0, sourceHeight}, ImGuiChildFlags_Borders);
                            if (editorCodeFont) {
                                ImGui::PushFont(editorCodeFont, 17.0f);
                            }
                            doc->editor.Render("Source", {0, 0});
                            if (editorCodeFont) {
                                ImGui::PopFont();
                            }
                            ImGui::EndChild();
                            ImGui::InvisibleButton(
                                "Errors divider",
                                {std::max(1.f, ImGui::GetContentRegionAvail().x), dividerHeight});
                            if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
                                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                            }
                            if (ImGui::IsItemActive()) {
                                doc->diagnosticsExtraHeight =
                                    std::clamp(errorsHeight - ImGui::GetIO().MouseDelta.y,
                                               oneLine,
                                               maximumErrors) -
                                    oneLine;
                            }
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip(
                                    "Drag to resize errors; double-click to collapse");
                            }
                            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                                doc->diagnosticsExtraHeight = 0;
                            }
                            if (ImGui::BeginChild(
                                    "Diagnostics", {0, errorsHeight}, ImGuiChildFlags_Borders)) {
                                if (doc->diagnostics.empty()) {
                                    ImGui::TextDisabled("No errors");
                                }
                                for (const auto& d : doc->diagnostics) {
                                    const std::string label = std::to_string(d.row) + ":" +
                                                              std::to_string(d.column) + " " +
                                                              d.message;
                                    if (ImGui::Selectable(label.c_str())) {
                                        doc->editor.SetCursor(
                                            {std::size_t(std::max(1, d.row) - 1),
                                             std::size_t(std::max(1, d.column) - 1)});
                                        doc->editor.SetFocus();
                                    }
                                }
                            }
                            ImGui::EndChild();
                            ImGui::EndTabItem();
                        }
                        if (!keep) {
                            closeId = doc->id;
                        }
                    }
                    ImGui::EndTabBar();
                }
                ImGui::EndChild();
            }
            ImGui::End();
        }
        auto closing = std::find_if(
            documents.begin(), documents.end(), [&](const auto& d) { return d->id == closeId; });
        if (closing != documents.end() && !(*closing)->dirty) {
            documents.erase(closing);
            closeId = 0;
        }
        if (closeId || exitDialog) {
            ImGui::OpenPopup("Unsaved script changes");
        }
        if (ImGui::BeginPopupModal(
                "Unsaved script changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextUnformatted(exitDialog ? "Save script buffers before exiting?"
                                              : "Save this script before closing?");
            auto finish = [&] {
                if (exitDialog) {
                    exitReady = true;
                    exitDialog = false;
                } else {
                    documents.erase(std::remove_if(documents.begin(),
                                                   documents.end(),
                                                   [&](const auto& d) { return d->id == closeId; }),
                                    documents.end());
                    closeId = 0;
                }
                ImGui::CloseCurrentPopup();
            };
            if (ImGui::Button("Save")) {
                bool ok = exitDialog ? saveAll() : false;
                if (!exitDialog) {
                    for (auto& d : documents) {
                        if (d->id == closeId) {
                            ok = save(*d);
                        }
                    }
                }
                if (ok) {
                    finish();
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) {
                if (exitDialog) {
                    for (auto& d : documents) {
                        d->editor.SetText(d->saved);
                        d->dirty = false;
                    }
                }
                finish();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) {
                closeId = 0;
                exitDialog = false;
                ImGui::CloseCurrentPopup();
            }
            if (!error.empty()) {
                ImGui::TextWrapped("%s", error.c_str());
            }
            ImGui::EndPopup();
        }
    }
};
