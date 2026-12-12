#pragma once
#include "assets/assets.hpp"
#include "assets/cubemap.hpp"
#include "assets/image_import.hpp"
#include "assets/texture_preview.hpp"
#include "audio/audio_preview.hpp"
#include "editor/asset_icons.hpp"
#include "editor/asset_preview_ui.hpp"
#include "editor/editor_history.hpp"
#include "editor/editor_layout.hpp"
#include "editor/editor_settings.hpp"

#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "platform/model_import_process.hpp"
#include "platform/open_location.hpp"
#include "platform/project_dialog.hpp"
#include "platform/system_trash.hpp"
#include "prefabs/prefab.hpp"
#include "project/project_assets.hpp"
#include "terrain/terrain_io.hpp"
#include <algorithm>
#include <deque>
#include <future>
#include <imgui_internal.h>
#include <set>

class AssetBrowser {
    enum class DeleteKind { Trash, Permanent };
    struct DeleteResult {
        DeleteKind kind = DeleteKind::Trash;
        std::filesystem::path root;
        std::string path, error;
        bool success = false, directory = false, selectedMoved = false;
        std::vector<TrashFile> receipts;
    };
    UntitledProjectAssets staging_;
    ProjectDialog extractPicker_;
    std::string extractingTexture_;
    std::future<DeleteResult> deleteJob_;
    std::string deletingPath_;
    std::filesystem::path deletingRoot_;
    DeleteKind deletingKind_ = DeleteKind::Trash;
    bool permanentDeletePopupPending_ = false;
    struct ModelGroup {
        std::filesystem::file_time_type stamp{};
        unsigned revision = ~0u;
        std::vector<std::string> children;
        std::map<std::string, std::string> names;
    };
    std::map<std::string, ModelGroup> modelGroups_;
    std::set<std::string> expandedModels_;
    std::set<std::string> selectedAssets_;
    std::string selectionAnchor_, selectionFolder_;
    void clearAssetSelection() {
        selected.clear();
        selectedAssets_.clear();
        selectionAnchor_.clear();
    }
    void focusAsset(const std::string& path) {
        if (!selectedAssets_.count(path)) {
            selectedAssets_.clear();
            selectedAssets_.insert(path);
            selectionAnchor_ = path;
        }
        selected = path;
    }
    void selectAsset(const std::string& path,
                     const std::vector<std::string>& visible,
                     bool toggle,
                     bool range) {
        if (range) {
            auto first = std::find(visible.begin(), visible.end(), selectionAnchor_);
            auto last = std::find(visible.begin(), visible.end(), path);
            if (first != visible.end() && last != visible.end()) {
                if (!toggle) {
                    selectedAssets_.clear();
                }
                if (last < first) {
                    std::swap(first, last);
                }
                selectedAssets_.insert(first, last + 1);
                selected = path;
                return;
            }
        }
        if (!toggle) {
            selectedAssets_.clear();
        }
        if (toggle && selectedAssets_.erase(path)) {
            selected = selectedAssets_.empty() ? std::string{} : *selectedAssets_.begin();
        } else {
            selectedAssets_.insert(path);
            selected = path;
        }
        selectionAnchor_ = path;
    }

    // UI snapshots only: all actual file operations still use AssetManager::resolve.
    // Never canonicalize/stat paths from a sort comparator or every drawn tile.
    std::filesystem::path listingRoot_;
    std::string listingFolder_;
    bool listingRecursive_ = false;
    unsigned listingRevision_ = ~0u;
    double listingUntil_ = 0, selectionCheckAt_ = 0;
    std::vector<std::string> listingFiles_;
    std::map<std::string, bool> listingDirectories_;

    std::string transientError_;
    double errorUntil_ = 0;
    std::string hoveredPreviewKey_;
    double hoveredPreviewSince_ = 0;
    int hoveredPreviewFrame_ = -2;

  public:
    AssetBrowser() {
        assets.root = staging_.path;
    }
    void setGridMode(bool grid) {
        grid_ = grid;
    }
    bool gridMode() const {
        return grid_;
    }
    const std::set<std::string>& selectedAssets() const {
        return selectedAssets_;
    }
    void requestScriptFileAction(const std::string& path, bool rename) {
        clearAssetSelection();
        focusAsset(path);
        currentFolder = std::filesystem::path(path).parent_path().generic_string();
        listingUntil_ = 0;
        renameRequested_ = rename;
        deleteRequested_ = !rename;
        panelOpen[5] = true;
    }
    AssetManager assets;
    Entity prefabCreation;
    std::string editPrefabRequest, spawnPrefabRequest, editCubemapRequest, spawnModelRequest,
        editAnimationRequest, editAnimatorRequest;
    std::string editScriptRequest;
    std::string selected, currentFolder;
    std::vector<std::pair<std::string, std::string>> movedAssets;
    EditorSettings settings;
    std::filesystem::path projectFolder;
    ProjectDialog dialog;
    ImGuiTextFilter search;
    TexturePreviewCache lowResolutionPreviews_;
    AudioPreview preview;
    struct ImportResult {
        std::filesystem::path root;
        std::string selected, error;
    };
    struct ImportRequest {
        AssetManager manager;
        std::string folder, path;
    };
    std::future<ImportResult> importJob_;
    std::deque<ImportRequest> importQueue_;
    std::string importErrors_, activeImportPath_;
    bool importing() const {
        return importJob_.valid() || !importQueue_.empty();
    }
    bool deleting() const {
        return deleteJob_.valid();
    }
    bool busy() const {
        return importing() || deleting();
    }
    void pollDelete(World& world, Entity selectedObject, EditorHistory* history) {
        if (!deleteJob_.valid() ||
            deleteJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        DeleteResult result;
        result.kind = deletingKind_;
        result.root = deletingRoot_;
        result.path = deletingPath_;
        try {
            result = deleteJob_.get();
        } catch (const std::exception& e) {
            result.error = e.what();
        } catch (...) {
            result.error = "Asset deletion failed with an unknown error";
        }
        deletingPath_.clear();
        deletingRoot_.clear();
        listingUntil_ = 0;

        if (result.kind == DeleteKind::Permanent) {
            if (result.success) {
                const auto inside = [&](const std::string& path) {
                    return path == result.path ||
                           path.rfind(result.path + "/", 0) == 0;
                };
                if (inside(currentFolder)) {
                    currentFolder = std::filesystem::path(result.path)
                                        .parent_path()
                                        .generic_string();
                }
                if (inside(selected)) {
                    clearAssetSelection();
                }
                preview.stop();
                AssetChanges::publish(result.root, result.path);
                assets.error.clear();
                permanentDelete_.clear();
                permanentRoot_.clear();
                permanentDeletePopupPending_ = false;
            } else {
                assets.error = result.error.empty() ? "Permanent deletion failed" : result.error;
                permanentDeletePopupPending_ = result.root == assets.root;
            }
            return;
        }

        if (!result.receipts.empty()) {
            auto receipts = std::make_shared<std::vector<TrashFile>>(std::move(result.receipts));
            const auto root = result.root;
            auto action = [receipts, root](bool redo) { applyTrashTransition(*receipts, root, redo); };
            try {
                if (!history) {
                    throw std::runtime_error("Asset deletion requires editor history");
                }
                history->recordAssetApplied(world, selectedObject, action);
            } catch (const std::exception& e) {
                try {
                    applyTrashTransition(*receipts, root, false);
                } catch (const std::exception& restoreError) {
                    assets.error = std::string(e.what()) + "; recovery failed: " + restoreError.what();
                    return;
                }
                assets.error = e.what();
                return;
            }
            publishTrashChanges(*receipts, root);
            if (result.selectedMoved) {
                clearAssetSelection();
                preview.stop();
            }
        }
        if (!result.success) {
            assets.error = result.error.empty() ? "Asset deletion failed" : result.error;
            if (result.directory && result.root == assets.root) {
                permanentDelete_ = result.path;
                permanentRoot_ = result.root;
                permanentDeletePopupPending_ = true;
            }
        } else {
            assets.error.clear();
        }
    }
    void startNextImport() {
        if (deleting() || importJob_.valid() || importQueue_.empty()) {
            return;
        }
        auto request = std::move(importQueue_.front());
        importQueue_.pop_front();
        activeImportPath_ = request.path;
        importJob_ = std::async(std::launch::async, [request = std::move(request)]() mutable {
            return runImport(std::move(request.manager), std::move(request.folder), request.path);
        });
    }
    void pollImport() {
        if (importJob_.valid() &&
            importJob_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                auto result = importJob_.get();
                if (!result.selected.empty()) {
                    AssetChanges::publish(result.root, result.selected);
                }
                if (!result.error.empty()) {
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 "Import '%s': %s",
                                 activeImportPath_.c_str(),
                                 result.error.c_str());
                }
                if (result.root == assets.root) {
                    if (!result.selected.empty()) {
                        selected = result.selected;
                        expandedModels_.insert(selected);
                    }
                    if (!result.error.empty()) {
                        importErrors_ +=
                            std::filesystem::path(activeImportPath_).filename().string() + ": " +
                            result.error + "\n";
                    }
                    assets.error = importErrors_;
                }
            } catch (const std::exception& e) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Import '%s': %s",
                             activeImportPath_.c_str(),
                             e.what());
                importErrors_ += std::string("Import failed: ") + e.what() + "\n";
                assets.error = importErrors_;
            }
        }
        startNextImport();
    }
    void importFile(const std::string& path) {
        if (path.empty()) {
            return;
        }
        if (!importing()) {
            importErrors_.clear();
            assets.error.clear();
        }
        // Own each SDL drop path immediately; later events can invalidate its pointer.
        // Capture root/folder now so navigation cannot redirect queued imports.
        importQueue_.push_back({assets, currentFolder, path});
        startNextImport();
    }
    static ImportResult
    runImport(AssetManager assets, std::string currentFolder, const std::string& path) {
        std::string selected;
        try {
            if (std::filesystem::is_directory(path)) {
                selected = assets.import(path, currentFolder);
                // Preserve source files and dependency layouts verbatim. Decode
                // models only when previewing or instantiating, never convert here.
            } else if (AssetManager::extension(path) == ".hdr") {
                selected = importHDR(assets, path, currentFolder);
            } else if (const auto extension = AssetManager::extension(path);
                       extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                       extension == ".bmp" || extension == ".tga") {
                selected = importTexture(assets, path, currentFolder);
            } else {
                selected = importableModel(path) ? importModelProcess(assets, path, currentFolder)
                                                 : assets.import(path, currentFolder);
            }
            assets.error.clear();
        } catch (const std::bad_alloc&) {
            assets.error =
                "Not enough memory to import this asset. Reduce the source size or close unused previews. "
                "Engine document/staging limits may also reject the allocation.";
        } catch (const std::exception& e) {
            assets.error = e.what();
        }
        return {assets.root, selected, assets.error};
    }
    // Rename a file or directory and keep descendant project references intact.
    void renameSelected(World& world, const std::string& name, bool fullPath = false) {
        if (embeddedAsset(selected)) {
            throw std::runtime_error(
                "Rename the owning model; embedded members are not standalone files");
        }
        std::filesystem::path leaf(name);
        if (!fullPath && !selected.empty() &&
            !std::filesystem::is_directory(assets.resolve(selected))) {
            const auto extension = std::filesystem::path(selected).extension();
            if (leaf.extension() != extension) {
                leaf += extension.string();
            }
        }
        if (selected.empty() || leaf.empty() || (!fullPath && leaf.has_parent_path()) ||
            leaf == ".." || leaf == "." || name.find('\0') != std::string::npos ||
            name.find('\\') != std::string::npos) {
            throw std::runtime_error("Use a name without directories");
        }
        const auto relative =
            fullPath ? std::filesystem::path(name).lexically_normal().generic_string()
                     : (std::filesystem::path(selected).parent_path() / leaf).generic_string();
        if (relative == selected) {
            return;
        }
        if (std::filesystem::exists(assets.resolve(relative))) {
            throw std::runtime_error("An asset with that name exists");
        }
        const bool directory = std::filesystem::is_directory(assets.resolve(selected));
        const auto sourcePath = assets.resolve(selected),
                   destinationPath = assets.resolve(relative);
        if (directory) {
            auto inside = destinationPath.lexically_relative(sourcePath);
            if (inside.empty() || *inside.begin() != "..") {
                throw std::runtime_error("Cannot move a folder into itself");
            }
        }
        auto remap = [&](std::string& path) {
            if (path == selected ||
                (embeddedAsset(path) && assetContainerPath(path).generic_string() == selected)) {
                path =
                    relative + (embeddedAsset(path) ? path.substr(path.find('#')) : std::string{});
                return true;
            }
            if (directory && path.size() > selected.size() &&
                path.compare(0, selected.size(), selected) == 0 && path[selected.size()] == '/') {
                path = relative + path.substr(selected.size());
                return true;
            }
            return false;
        };

        const bool moveScale = !directory && sourceModelAsset(selected) &&
                               std::filesystem::exists(assets.resolve(selected + ".import.json"));
        if (moveScale && std::filesystem::exists(assets.resolve(relative + ".import.json"))) {
            throw std::runtime_error("Import settings already exist at the destination");
        }
        std::filesystem::rename(assets.resolve(selected), assets.resolve(relative));
        if (moveScale) {
            try {
                std::filesystem::rename(assets.resolve(selected + ".import.json"),
                                        assets.resolve(relative + ".import.json"));
            } catch (...) {
                std::filesystem::rename(assets.resolve(relative), assets.resolve(selected));
                throw;
            }
        }
        world.each<MeshRenderer>([&](Entity, MeshRenderer& mesh) {
            remap(mesh.model);
            remap(mesh.lightmap);
        });
        world.each<Terrain>([&](Entity, Terrain& t) {
            if (remap(t.asset)) {
                t.loaded = assets.resolve(t.asset).generic_string();
            }
            if (t.data) {
                bool copy = false;
                for (const auto& layer : t.data->layers) {
                    auto path = layer.texture;
                    copy |= remap(path);
                    path = layer.normalMap;
                    copy |= remap(path);
                    path = layer.material;
                    copy |= remap(path);
                }
                for (const auto* types : {&t.data->grassTypes, &t.data->treeTypes}) {
                    for (const auto& type : *types) {
                        auto path = type.asset;
                        copy |= remap(path);
                    }
                }
                auto atlas = t.data->lightmap;
                copy |= remap(atlas);
                if (copy) {
                    if (!t.data.unique()) {
                        t.data = Terrains::makeData(*t.data);
                    }
                    for (auto& layer : t.data->layers) {
                        remap(layer.texture);
                        remap(layer.normalMap);
                        remap(layer.material);
                    }
                    for (auto* types : {&t.data->grassTypes, &t.data->treeTypes}) {
                        for (auto& type : *types) {
                            if (remap(type.asset)) {
                                type.geometryLease.reset();
                                type.geometryKey.clear();
                                type.textureLease = {};
                            }
                        }
                    }
                    remap(t.data->lightmap);
                    t.data->revision = Terrains::nextRevision();
                }
            }
        });

        world.each<Collider>([&](Entity, Collider& collider) { remap(collider.model); });
        world.each<LightShafts>([&](Entity, LightShafts& s) { remap(s.texture); });
        auto remapLight = [&](Entity, auto& l) {
            remap(l.cookie);
            remap(l.bake);
        };
        world.each<DirectionalLight>(remapLight);
        world.each<PointLight>(remapLight);
        world.each<SpotLight>(remapLight);
        world.each<ParticleSystem>([&](Entity, ParticleSystem& p) { remap(p.texture); });
        world.each<Animation>([&](Entity, Animation& a) {
            remap(a.clip);
            remap(a.model);
        });

        world.each<LuauScript>([&](Entity, LuauScript& script) {
            for (auto* item : scriptSlots(script)) {
                remap(item->path);
            }
        });
        world.each<Animator>([&](Entity, Animator& a) { remap(a.controller); });
        world.each<PrefabInstance>([&](Entity, PrefabInstance& link) { remap(link.asset); });
        world.each<MeshRenderer>([&](Entity, MeshRenderer& r) {
            remap(r.material);
            remap(r.materialValues.texture);
            remap(r.materialValues.normalMap);
        });
        for (const auto& file : assets.files()) {
            const auto extension = AssetManager::extension(file);
            if (extension == ".leanim" || extension == ".prefab" || extension == ".level" ||
                extension == ".cubemap" || extension == ".terrain" || extension == ".controller") {
                try {
                    auto doc = readJsonFile(assets.resolve(file), 256 * 1024 * 1024);
                    bool changed = false;
                    auto update = [&](auto&& self, Json& value, const std::string& key) -> void {
                        if (value.is_object()) {
                            for (auto it = value.begin(); it != value.end(); ++it) {
                                self(self, it.value(), it.key());
                            }
                        } else if (value.is_array()) {
                            for (auto& child : value) {
                                self(self, child, key);
                            }
                        } else if (value.is_string()) {
                            const std::string keys =
                                "|subAssets|dataFolder|mesh|settings|material|texture|normalMap|cookie|bake|model|lightmap|clip|controller|asset|path|hdr|cubemap|right|left|top|bottom|front|back|";
                            if (keys.find("|" + key + "|") == std::string::npos) {
                                return;
                            }
                            auto path = value.get<std::string>();
                            if (remap(path)) {
                                value = path;
                                changed = true;
                            }
                        }
                    };
                    update(update, doc, "");
                    if (changed) {
                        writeJsonFile(assets.resolve(file), doc);
                        AssetChanges::publish(assets.root, file);
                    }
                } catch (const std::exception& e) {
                    assets.error = e.what();
                }
            }
            if (modelAsset(file) && !sourceModelAsset(file)) {
                try {
                    auto document = modelDocument(assets, file);
                    bool changed = false;
                    if (document.contains("subAssetNames") &&
                        document["subAssetNames"].is_object()) {
                        Json names = Json::object();
                        for (auto it = document["subAssetNames"].begin();
                             it != document["subAssetNames"].end();
                             ++it) {
                            auto path = it.key();
                            changed |= remap(path);
                            names[path] = it.value();
                        }
                        document["subAssetNames"] = std::move(names);
                    }
                    if (document.contains("subAssets")) {
                        for (auto& entry : document["subAssets"]) {
                            auto value = entry.get<std::string>();
                            changed |= remap(value);
                            entry = value;
                        }
                    }
                    if (document.contains("dataFolder")) {
                        auto value = document.at("dataFolder").get<std::string>();
                        changed |= remap(value);
                        document["dataFolder"] = value;
                    }
                    if (document.contains("settings")) {
                        auto value = document.at("settings").get<std::string>();
                        changed |= remap(value);
                        document["settings"] = value;
                    }
                    if (document.contains("parts")) {
                        for (auto& part : document["parts"]) {
                            for (const char* key : {"mesh", "material"}) {
                                auto value = part.at(key).get<std::string>();
                                changed |= remap(value);
                                part[key] = value;
                            }
                        }
                    }
                    if (document.contains("embeddedAssets")) {
                        for (auto& member : document["embeddedAssets"]) {
                            for (const char* key : {"settings", "model"}) {
                                if (member.contains(key)) {
                                    auto value = member[key].get<std::string>();
                                    changed |= remap(value);
                                    member[key] = value;
                                }
                            }
                        }
                    }
                    if (changed) {
                        writeJsonFile(assets.resolve(file), document);
                        AssetChanges::publish(assets.root, file);
                    }
                } catch (const std::exception& error) {
                    assets.error = error.what();
                }
            }
            if (materialAsset(file)) {
                try {
                    auto p = loadMaterial(assets, file);
                    bool changed = false;
                    changed |= remap(p.texture);
                    changed |= remap(p.normalMap);
                    if (changed) {
                        saveMaterial(assets, file, p);
                        AssetChanges::publish(assets.root, file);
                    }
                } catch (...) {
                }
            }
        }
        world.each<AudioSource>([&](Entity, AudioSource& a) { remap(a.clip); });
        world.each<Skybox>([&](Entity, Skybox& sky) {
            for (auto* path : {&sky.right,
                               &sky.left,
                               &sky.top,
                               &sky.bottom,
                               &sky.front,
                               &sky.back,
                               &sky.hdr,
                               &sky.cubemap}) {
                remap(*path);
            }
        });
        remap(currentFolder);
        preview.stop();
        movedAssets.emplace_back(selected, relative);
        selected = relative;
        AssetChanges::publish(assets.root, movedAssets.back().first);
        AssetChanges::publish(assets.root, relative);
    }
    std::string clipboardPath_, pasteFolder_;
    std::vector<std::string> clipboardPaths_, dragPaths_;
    std::filesystem::path dragRoot_;
    std::vector<std::string> selectionFiles() const {
        std::set<std::string> paths = selectedAssets_;
        if (paths.empty() && !selected.empty()) {
            paths.insert(selected);
        }
        std::vector<std::string> result;
        for (const auto& path : paths) {
            if (embeddedAsset(path)) {
                continue; // Virtual members are not filesystem assets.
            }
            // A model import sidecar follows its owner through rename/copy.
            constexpr const char* suffix = ".import.json";
            if (path.size() > 12 && path.compare(path.size() - 12, 12, suffix) == 0) {
                const auto owner = path.substr(0, path.size() - 12);
                if (paths.count(owner) && sourceModelAsset(owner)) {
                    continue;
                }
            }
            bool covered = false;
            for (auto parent = std::filesystem::path(path).parent_path(); !parent.empty();
                 parent = parent.parent_path()) {
                if (paths.count(parent.generic_string())) {
                    covered = true;
                    break;
                }
            }
            if (!covered) {
                result.push_back(path);
            }
        }
        return result;
    }
    void acceptAssetDrop(const std::string& folder) {
        if (const auto* payload = ImGui::AcceptDragDropPayload("ASSET_PATH")) {
            if (payload->IsDelivery() && dragRoot_ == assets.root && !dragPaths_.empty()) {
                clipboardPaths_ = dragPaths_;
                clipboardPath_ = clipboardPaths_.front();
                clipboardRoot_ = assets.root;
                clipboardCut_ = !ImGui::GetIO().KeyCtrl;
                pasteFolder_ = folder;
                pasteRequested_ = true;
            }
        }
    }
    std::filesystem::path clipboardRoot_;
    bool clipboardCut_ = false, pasteRequested_ = false;
    void copySelected(bool cut) {
        clipboardPaths_ = selectionFiles();
        clipboardPath_ = clipboardPaths_.empty() ? std::string{} : clipboardPaths_.front();
        clipboardRoot_ = assets.root;
        clipboardCut_ = cut;
    }
    void pasteAssets(World& world, const std::string& folder) {
        if (clipboardPaths_.empty() || clipboardRoot_ != assets.root) {
            throw std::runtime_error("Copy or cut assets from this project first");
        }
        if (!std::filesystem::is_directory(assets.resolve(folder))) {
            throw std::runtime_error("Choose an existing destination folder");
        }
        // Validate the whole selection before making filesystem changes.
        for (const auto& path : clipboardPaths_) {
            const auto source = assets.resolve(path);
            if (!std::filesystem::exists(source)) {
                throw std::runtime_error("Asset no longer exists: " + path);
            }
            if (std::filesystem::is_directory(source)) {
                const auto inside = assets.resolve(folder).lexically_relative(source);
                if (inside.empty() || *inside.begin() != "..") {
                    throw std::runtime_error("Cannot transfer a folder inside itself");
                }
            }
        }
        const auto paths = clipboardPaths_;
        movedAssets.reserve(movedAssets.size() + paths.size());
        std::set<std::string> completed;
        size_t count = 0;
        try {
            for (const auto& path : paths) {
                clipboardPath_ = path;
                if (clipboardCut_ &&
                    std::filesystem::path(path).parent_path().generic_string() == folder) {
                    selected = path; // Moving into the same folder is a no-op, not a rename.
                } else {
                    pasteOneAsset(world, folder);
                }
                ++count;
                completed.insert(selected);
            }
        } catch (...) {
            if (clipboardCut_) {
                clipboardPaths_.erase(clipboardPaths_.begin(), clipboardPaths_.begin() + count);
            }
            clipboardPath_ = clipboardPaths_.empty() ? std::string{} : clipboardPaths_.front();
            selectedAssets_ = std::move(completed);
            listingUntil_ = 0;
            throw; // Completed transfers remain valid; remaining cuts can be retried.
        }
        if (clipboardCut_) {
            clipboardPaths_.clear();
        }
        clipboardPath_ = clipboardPaths_.empty() ? std::string{} : clipboardPaths_.front();
        selectedAssets_ = std::move(completed);
        selectionAnchor_ = selected;
        listingUntil_ = 0;
    }
    void pasteOneAsset(World& world, const std::string& folder) {
        if (clipboardPath_.empty() || clipboardRoot_ != assets.root) {
            throw std::runtime_error("Copy an asset from this project first");
        }
        const auto source = assets.resolve(clipboardPath_);
        const bool directory = std::filesystem::is_directory(source);
        auto leaf = source.filename();
        std::string target = (std::filesystem::path(folder) / leaf).generic_string();
        auto inside = assets.resolve(folder).lexically_relative(source);
        if (directory && (inside.empty() || *inside.begin() != "..")) {
            throw std::runtime_error("Cannot paste a folder inside itself");
        }
        for (unsigned n = 2; std::filesystem::exists(assets.resolve(target)); ++n) {
            target = (std::filesystem::path(folder) /
                      ((directory ? leaf.string() : leaf.stem().string()) + " (" +
                       std::to_string(n) + ")" + (directory ? "" : leaf.extension().string())))
                         .generic_string();
        }
        const auto old = clipboardPath_;
        if (clipboardCut_) {
            selected = old;
            renameSelected(world, target, true);
            clipboardPath_.clear();
        } else {
            const auto copied = assets.import(source, folder, true);
            // Only references inside the copied tree are changed. The original
            // hierarchy and all existing scene instances keep their own assets.
            const auto destination = assets.resolve(copied);
            auto remap = [&](auto&& self, Json& value, const std::string& key) -> void {
                if (key == "subAssetNames" && value.is_object()) {
                    Json names = Json::object();
                    for (auto it = value.begin(); it != value.end(); ++it) {
                        auto path = it.key();
                        if (path == old ||
                            (embeddedAsset(path) &&
                             assetContainerPath(path).generic_string() == old) ||
                            (directory && path.rfind(old + "/", 0) == 0)) {
                            path = copied + path.substr(old.size());
                        }
                        names[path] = it.value();
                    }
                    value = std::move(names);
                } else if (value.is_object()) {
                    for (auto it = value.begin(); it != value.end(); ++it) {
                        self(self, it.value(), it.key());
                    }
                } else if (value.is_array()) {
                    for (auto& child : value) {
                        self(self, child, key);
                    }
                } else if (value.is_string()) {
                    const std::string keys =
                        "|subAssets|dataFolder|mesh|settings|material|texture|normalMap|cookie|bake|model|lightmap|clip|controller|asset|path|hdr|cubemap|right|left|top|bottom|front|back|";
                    if (keys.find("|" + key + "|") == std::string::npos) {
                        return;
                    }
                    auto p = value.get<std::string>();
                    if (p == old ||
                        (embeddedAsset(p) && assetContainerPath(p).generic_string() == old) ||
                        (directory && p.size() > old.size() && p.compare(0, old.size(), old) == 0 &&
                         p[old.size()] == '/')) {
                        value = copied + p.substr(old.size());
                    }
                }
            };
            auto fix = [&](const std::filesystem::path& file) {
                const auto ext = AssetManager::extension(file);
                if (ext != ".mesh" && ext != ".model" && ext != ".lemesh" && ext != ".leanim" &&
                    ext != ".mat" && ext != ".prefab" && ext != ".level" && ext != ".cubemap" &&
                    ext != ".terrain" && ext != ".controller") {
                    return;
                }
                auto doc = readJsonFile(file, 256 * 1024 * 1024);
                remap(remap, doc, "");
                writeJsonFile(file, doc);
            };
            try {
                if (directory) {
                    for (const auto& entry :
                         std::filesystem::recursive_directory_iterator(destination)) {
                        if (entry.is_regular_file()) {
                            fix(entry.path());
                        }
                    }
                } else {
                    fix(destination);
                    if (sourceModelAsset(old) &&
                        std::filesystem::exists(assets.resolve(old + ".import.json"))) {
                        std::filesystem::copy_file(assets.resolve(old + ".import.json"),
                                                   assets.resolve(copied + ".import.json"));
                    }
                }
            } catch (...) {
                std::error_code ec;
                std::filesystem::remove_all(destination, ec);
                throw;
            }
            selected = copied;
            AssetChanges::publish(assets.root, copied);
        }
        assets.error.clear();
    }

  public:
    // Uses the same reference-remapping and Trash/history machinery as the browser.
    void resolveExportConflict(World& world,
                               EditorHistory&,
                               Entity,
                               const std::string& path,
                               const std::string& newName,
                               bool remove) {
        if (busy()) {
            throw std::runtime_error("Another asset operation is still running");
        }
        if (path.empty() || embeddedAsset(path) ||
            std::filesystem::is_symlink(assets.root / path) ||
            !std::filesystem::is_regular_file(assets.resolve(path))) {
            throw std::runtime_error("Conflicting asset changed or is not a standalone file: " +
                                     path);
        }
        if (remove) {
            if (deleting()) {
                throw std::runtime_error("Another asset operation is still running");
            }
            // Preserve export-conflict semantics: remove only the exact file,
            // not its model-owned sidecars or generated data directory.
            startTrashDelete(path, false);
            return;
        } else {
            const std::filesystem::path leaf(newName);
            if (leaf.empty() || leaf.has_parent_path() || leaf == "." || leaf == ".." ||
                newName.find('\\') != std::string::npos) {
                throw std::runtime_error("Use a new filename without directories");
            }
            auto destination = std::filesystem::path(path).parent_path() / leaf;
            if (destination.extension() != std::filesystem::path(path).extension()) {
                destination += std::filesystem::path(path).extension().string();
            }
            auto folded = [](std::string value) {
                for (auto& c : value) {
                    c = char(std::tolower(static_cast<unsigned char>(c)));
                }
                return value;
            };
            const auto target = folded(destination.generic_string());
            for (const auto& file : assets.files()) {
                if (folded(file) == target) {
                    throw std::runtime_error("Rename would conflict with existing file: " + file);
                }
            }
            const auto old = selected;
            selected = path;
            try {
                renameSelected(world, newName);
            } catch (...) {
                selected = old;
                throw;
            }
        }
        listingUntil_ = 0;
    }
    void setRoot(const std::filesystem::path& root) {
        // An in-flight worker owns its old manager and may finish there. Never
        // redirect its remaining queue into a newly opened project.
        importQueue_.clear();
        importErrors_.clear();
        preview.stop();
        clipboardPath_.clear();
        clipboardPaths_.clear();
        dragPaths_.clear();
        modelGroups_.clear();
        expandedModels_.clear();
        transientError_.clear();
        errorUntil_ = 0;
        assets.root = root;
        listingUntil_ = selectionCheckAt_ = 0;
        currentFolder.clear();
        clearAssetSelection();
    }
    // Main-thread, CPU-only maintenance; safe without an ImGui frame or GPU work.
    void pollImports() {
        pollImport();
        if (auto result = dialog.poll()) {
            if (!result->error.empty()) {
                assets.error = result->error;
            } else if (!result->paths.empty()) {
                for (const auto& path : result->paths) {
                    importFile(path);
                }
            } else if (!result->path.empty()) {
                importFile(result->path);
            }
        }
    }
    void draw(SDL_Window* window,
              World& world,
              Entity selectedObject,
              bool editable,
              EditorHistory* history = nullptr) {
        if (auto chosen = extractPicker_.poll()) {
            try {
                if (!chosen->error.empty()) {
                    throw std::runtime_error(chosen->error);
                }
                if (!chosen->path.empty()) {
                    const auto destination = std::filesystem::weakly_canonical(chosen->path);
                    const auto folder =
                        destination
                            .lexically_relative(std::filesystem::weakly_canonical(assets.root))
                            .generic_string();
                    const auto checked = assets.resolve(folder == "." ? "" : folder);
                    if (!std::filesystem::is_directory(checked)) {
                        throw std::runtime_error("Choose a folder inside Assets");
                    }
                    const auto bytes =
                        readAssetBytes(assets.resolve(extractingTexture_), 32 * 1024 * 1024);
                    const auto leaf = std::filesystem::path(embeddedAssetName(extractingTexture_));
                    auto target = checked / leaf;
                    for (unsigned n = 2;
                         std::filesystem::exists(target) || std::filesystem::is_symlink(target);
                         ++n) {
                        target = checked / (leaf.stem().string() + " (" + std::to_string(n) + ")" +
                                            leaf.extension().string());
                    }
                    std::ofstream output(target, std::ios::binary);
                    output.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                    output.close();
                    if (!output) {
                        std::filesystem::remove(target);
                        throw std::runtime_error("Cannot extract packed texture");
                    }
                    selected =
                        target.lexically_relative(std::filesystem::weakly_canonical(assets.root))
                            .generic_string();
                    listingUntil_ = 0;
                }
            } catch (const std::exception& e) {
                assets.error = e.what();
            }
            extractingTexture_.clear();
        }

        pollImports();
        pollDelete(world, selectedObject, history);
        preview.update();
        lowResolutionPreviews_.beginFrame(assets);
        if (deleting() && dockedEditor && !panelOpen[5]) {
            const auto* viewport = ImGui::GetMainViewport();
            ImGui::SetNextWindowPos(
                ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 14,
                       viewport->WorkPos.y + 14),
                ImGuiCond_Always,
                ImVec2(1, 0));
            ImGui::SetNextWindowBgAlpha(0.96f);
            if (ImGui::Begin("Asset operation",
                             nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDecoration |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing)) {
                ImGui::TextUnformatted(deletingKind_ == DeleteKind::Trash
                                           ? "Moving asset to Trash..."
                                           : "Permanently deleting folder...");
                ImGui::TextWrapped("%s", deletingPath_.c_str());
            }
            ImGui::End();
        }
        if (!deleting() && ImGui::GetTime() >= selectionCheckAt_) {
            selectionCheckAt_ = ImGui::GetTime() + 1.0;
            for (auto it = selectedAssets_.begin(); it != selectedAssets_.end();) {
                if (!std::filesystem::exists(assetContainerPath(assets.resolve(*it)))) {
                    it = selectedAssets_.erase(it);
                } else {
                    ++it;
                }
            }
            if (!selected.empty() &&
                !std::filesystem::exists(assetContainerPath(assets.resolve(selected)))) {
                selected = selectedAssets_.empty() ? std::string{} : *selectedAssets_.begin();
                selectionAnchor_ = selected;
            }
        }
        if (dockedEditor && !panelOpen[5]) {
            return;
        }
        if (beginEditorPanel("Assets")) {
            if (importing()) {
                ImGui::Text("Importing assets: %zu waiting", importQueue_.size());
                ImGui::TextWrapped("%s", activeImportPath_.c_str());
                ImGui::TextDisabled(
                    "One worker is converting and compressing meshes. Asset edits are paused.");
                ImGui::End();
                return;
            }
            if (deleting()) {
                ImGui::TextUnformatted(deletingKind_ == DeleteKind::Trash
                                           ? "Moving asset to Trash..."
                                           : "Permanently deleting folder...");
                ImGui::TextWrapped("%s", deletingPath_.c_str());
                ImGui::TextDisabled("Filesystem work is running in the background.");
                ImGui::End();
                return;
            }

            const bool shortcutFocus =
                ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                !ImGui::GetIO().WantTextInput &&
                !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) && editable &&
                !dialog.pending();
            ImGui::TextDisabled(
                "%s",
                currentFolder.empty()
                    ? "Assets"
                    : std::filesystem::path(currentFolder).filename().string().c_str());
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", (assets.root / currentFolder).string().c_str());
            }
            ImGui::SameLine();
            if (!currentFolder.empty() && ImGui::ArrowButton("##UpFolder", ImGuiDir_Up)) {
                currentFolder = std::filesystem::path(currentFolder).parent_path().generic_string();
                clearAssetSelection();
            }
            if (!currentFolder.empty() && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Up one folder");
            }
            if (!currentFolder.empty()) {
                ImGui::SameLine();
            }
            ImGui::BeginDisabled(!editable || dialog.pending());
            ImGui::SetCursorPosX(
                std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - 200));
            if (ImGui::Button("\xef\x95\xad##Import", ImVec2(32, 26))) {
                ImGui::OpenPopup("Import assets");
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(
                    "Import files/models, or import folders with their complete structure");
            }
            if (ImGui::BeginPopup("Import assets")) {
                if (ImGui::MenuItem("Files / Models")) {
                    dialog.showImport(window);
                }
                if (ImGui::MenuItem("Folder (keep structure)...")) {
                    dialog.showImportDirectory(window);
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Folder...##ImportFolder", ImVec2(80, 26))) {
                dialog.showImportDirectory(window);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(
                    "Import folders into the current Assets folder, preserving nested files and empty folders. You can also drop a folder from Explorer.");
            }
            ImGui::SameLine();

            if (ImGui::Button("\xef\x99\x9e##NewFolder", ImVec2(32, 26))) {
                createFolder();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("New Folder");
            }

            ImGui::EndDisabled();
            if (!assets.error.empty() || !preview.error.empty()) {
                transientError_ = assets.error.empty() ? preview.error : assets.error;
                assets.error.clear();
                preview.error.clear();
                errorUntil_ = ImGui::GetTime() + 5;
            }
            search.Draw("Search assets", -1);
            ImGui::BeginChild("Asset files", ImVec2(0, -32));
            try {
                const bool rootChanged = listingRoot_ != assets.root;
                const bool refreshListing = rootChanged || listingFolder_ != currentFolder ||
                                            listingRecursive_ != search.IsActive() ||
                                            listingRevision_ != modelAssetRevision ||
                                            ImGui::GetTime() >= listingUntil_;
                if (refreshListing) {
                    if (rootChanged) {
                        modelGroups_.clear();
                        expandedModels_.clear();
                    }
                    listingUntil_ = ImGui::GetTime() + 1.0;
                    std::vector<std::string> nextFiles;
                    std::map<std::string, bool> nextDirectories;
                    if (!currentFolder.empty() &&
                        !std::filesystem::is_directory(assets.resolve(currentFolder))) {
                        currentFolder.clear();
                    }
                    const auto folder = assets.resolve(currentFolder);
                    if (search.IsActive()) {
                        for (const auto& path : assets.files()) {
                            if (currentFolder.empty() || path.rfind(currentFolder + "/", 0) == 0) {
                                nextFiles.push_back(path);
                                nextDirectories[path] = false;
                            }
                        }
                    } else if (std::filesystem::is_directory(folder)) {
                        for (const auto& entry : std::filesystem::directory_iterator(folder)) {
                            if (nextFiles.size() >= 10000) {
                                break;
                            }
                            if (entry.is_symlink()) {
                                continue;
                            }
                            const bool directory = entry.is_directory();
                            if (directory || entry.is_regular_file()) {
                                auto path =
                                    entry.path().lexically_relative(folder).generic_string();
                                path =
                                    (std::filesystem::path(currentFolder) / path).generic_string();
                                assets.resolve(path); // validate once while collecting the snapshot
                                nextDirectories[path] = directory;
                                nextFiles.push_back(std::move(path));
                            }
                        }
                    }
                    std::sort(
                        nextFiles.begin(), nextFiles.end(), [&](const auto& a, const auto& b) {
                            const bool da = nextDirectories.at(a), db = nextDirectories.at(b);
                            return da != db ? da > db : a < b;
                        });
                    listingFiles_ = std::move(nextFiles);
                    listingDirectories_ = std::move(nextDirectories);
                    listingRoot_ = assets.root;
                    listingFolder_ = currentFolder;
                    listingRecursive_ = search.IsActive();
                    listingRevision_ = modelAssetRevision;
                }
                auto files = listingFiles_;
                std::map<std::string, std::string> childOwners, childNames;
                // Root model names sort before their namespaced child files.
                // Cache only the small manifest, not the decoded geometry.
                for (const auto& file : files) {
                    if (!modelAsset(file) || embeddedAsset(file) || childOwners.count(file)) {
                        continue;
                    }
                    auto& group = modelGroups_[file];
                    try {
                        const auto stamp = refreshListing || group.revision != modelAssetRevision
                                               ? std::filesystem::last_write_time(
                                                     assetContainerPath(assets.resolve(file)))
                                               : group.stamp;
                        if (group.revision != modelAssetRevision || group.stamp != stamp) {
                            group = {};
                            group.stamp = stamp;
                            group.revision = modelAssetRevision;
                            const auto docOwner = modelMetadata(assets, file);
                            const auto& doc = *docOwner;
                            if (doc.contains("subAssets") && doc["subAssets"].is_array() &&
                                doc["subAssets"].size() <= 10000) {
                                const auto names = doc.value("subAssetNames", Json::object());
                                for (const auto& entry : doc["subAssets"]) {
                                    const auto child = entry.get<std::string>();
                                    if (child != file &&
                                        std::filesystem::path(child).parent_path() ==
                                            std::filesystem::path(file).parent_path()) {
                                        assets.resolve(child);
                                        group.children.push_back(child);
                                        group.names[child] = names.value(
                                            child, std::filesystem::path(child).stem().string());
                                    }
                                }
                            }
                        }
                        for (const auto& child : group.children) {
                            childOwners[child] = file;
                            childNames[child] = group.names[child];
                        }
                    } catch (
                        const std::exception&) { /* Invalid files remain selectable/deletable. */
                    }
                }
                std::vector<std::string> grouped;
                for (const auto& file : files) {
                    if (childOwners.count(file)) {
                        continue;
                    }
                    grouped.push_back(file);
                    const auto group = modelGroups_.find(file);
                    if (group != modelGroups_.end() &&
                        (expandedModels_.count(file) || search.IsActive())) {
                        for (const auto& child : group->second.children) {
                            if (childOwners[child] == file &&
                                (embeddedAsset(child) || (listingDirectories_.count(child) &&
                                                          !listingDirectories_.at(child)))) {
                                if (embeddedAsset(child)) {
                                    listingDirectories_[child] = false;
                                }
                                grouped.push_back(child);
                            }
                        }
                    }
                }
                files = std::move(grouped);
                if (selectionFolder_ != currentFolder) {
                    clearAssetSelection();
                    selectionFolder_ = currentFolder;
                }
                if (selected.empty()) {
                    selectedAssets_.clear();
                } else if (!selectedAssets_.count(selected)) {
                    focusAsset(selected);
                }
                std::vector<std::string> visibleFiles;
                for (const auto& file : files) {
                    const auto name = childNames.count(file)
                                          ? childNames.at(file)
                                          : std::filesystem::path(file).stem().string();
                    if (search.PassFilter(file.c_str()) || search.PassFilter(name.c_str())) {
                        visibleFiles.push_back(file);
                    }
                }
                if (shortcutFocus && ImGui::GetIO().KeyCtrl &&
                    ImGui::IsKeyPressed(ImGuiKey_A, false)) {
                    selectedAssets_.clear();
                    selectedAssets_.insert(visibleFiles.begin(), visibleFiles.end());
                    selected = visibleFiles.empty() ? std::string{} : visibleFiles.front();
                    selectionAnchor_ = selected;
                }
                if (shortcutFocus && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                    clearAssetSelection();
                }
                ImGui::TextDisabled(
                    "%zu selected | Ctrl-click toggle, Shift-click range, Ctrl+A select all",
                    selectedAssets_.size());
                const int columns =
                    grid_ ? std::clamp(
                                static_cast<int>(ImGui::GetContentRegionAvail().x /
                                                 (std::max(100.f, iconSize_ + 40) + gridSpacing_)),
                                1,
                                64)
                          : 1;
                if (ImGui::BeginTable("Asset items", columns, ImGuiTableFlags_SizingStretchSame)) {
                    for (const auto& file : visibleFiles) {
                        const bool folderItem = listingDirectories_.at(file);
                        const auto assetPath = std::filesystem::path(file);
                        const std::string fullName = childNames.count(file) ? childNames.at(file)
                                                     : folderItem ? assetPath.filename().string()
                                                                  : assetPath.stem().string();
                        if (!search.PassFilter(file.c_str()) &&
                            !search.PassFilter(fullName.c_str())) {
                            continue;
                        }
                        const bool expandable =
                            modelGroups_.count(file) && !modelGroups_.at(file).children.empty();
                        const bool childItem = childOwners.count(file) != 0;
                        std::size_t end = 0;
                        int characters = 0;
                        for (; end < fullName.size() && characters < 12; ++end) {
                            if ((static_cast<unsigned char>(fullName[end]) & 0xc0) != 0x80) {
                                ++characters;
                            }
                        }
                        while (end < fullName.size() &&
                               (static_cast<unsigned char>(fullName[end]) & 0xc0) == 0x80) {
                            ++end;
                        }
                        const std::string display =
                            folderItem
                                ? fullName
                                : fullName.substr(0, end) + (end < fullName.size() ? "..." : "");
                        ImGui::TableNextColumn();
                        ImGui::PushID(file.c_str());
                        if (!grid_ && childItem) {
                            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 18);
                        }
                        const auto iconPosition = ImGui::GetCursorScreenPos();
                        if (!grid_) {
                            ImGui::Dummy(ImVec2(iconSize_ + 4, iconSize_));
                            ImGui::SameLine();
                        }
                        const bool clicked = ImGui::Selectable(
                            "##tile",
                            selectedAssets_.count(file) != 0,
                            ImGuiSelectableFlags_AllowDoubleClick |
                                ImGuiSelectableFlags_AllowOverlap,
                            ImVec2(0,
                                   grid_ ? iconSize_ + ImGui::GetFontSize() + 24 + gridSpacing_
                                         : iconSize_ + 4));
                        const auto itemMin = ImGui::GetItemRectMin(),
                                   itemMax = ImGui::GetItemRectMax();
                        if (editable && folderItem && ImGui::BeginDragDropTarget()) {
                            acceptAssetDrop(file);
                            ImGui::EndDragDropTarget();
                        }
                        const unsigned thumbnail =
                            !folderItem && ImGui::IsItemVisible() &&
                                    (textureAsset(file) || materialAsset(file))
                                ? lowResolutionPreviews_.texture(assets, file)
                                : 0;
                        constexpr bool thumbnailFlip = false;
                        if (!grid_) {
                            fileBadge(file,
                                      iconPosition,
                                      folderItem,
                                      thumbnail,
                                      iconSize_,
                                      thumbnailFlip);
                        }
                        const bool itemHovered = ImGui::IsMouseHoveringRect(itemMin, itemMax);
                        const bool tooltipHovered = itemHovered && ImGui::IsItemHovered();
                        if (tooltipHovered) {
                            const auto key = assets.root.generic_string() + "/" + file;
                            if (hoveredPreviewKey_ != key ||
                                hoveredPreviewFrame_ < ImGui::GetFrameCount() - 1) {
                                hoveredPreviewKey_ = key;
                                hoveredPreviewSince_ = ImGui::GetTime();
                            }
                            hoveredPreviewFrame_ = ImGui::GetFrameCount();
                        }
                        if (tooltipHovered && ImGui::GetTime() - hoveredPreviewSince_ >= 1.5 &&
                            ImGui::BeginTooltip()) {
                            ImGui::TextUnformatted(fullName.c_str());
                            const std::string type = folderItem            ? "Folder"
                                                     : modelAsset(file)    ? "3D Model"
                                                     : materialAsset(file) ? "Material"
                                                     : textureAsset(file)  ? "Texture"
                                                     : (AssetManager::extension(file) == ".luau" ||
                                                        AssetManager::extension(file) == ".lua" ||
                                                        AssetManager::extension(file) == ".ls")
                                                         ? "Script"
                                                     : (AssetManager::extension(file) == ".lua" ||
                                                        AssetManager::extension(file) == ".ls")
                                                         ? "Text"
                                                     : AssetManager::extension(file) == ".rml"
                                                         ? "RML UI document"
                                                     : AssetManager::extension(file) == ".rcss"
                                                         ? "RCSS stylesheet"
                                                     : cubemapAsset(file) ? "Cubemap"
                                                     : audioAsset(file)   ? "Audio"
                                                     : AssetManager::extension(file) == ".prefab"
                                                         ? "Prefab"
                                                         : AssetManager::extension(file);
                            ImGui::Text("Type: %s", type.c_str());
                            ImGui::EndTooltip();
                        }
                        {
                            const auto a = itemMin, b = itemMax;
                            auto* draw = ImGui::GetWindowDrawList();
                            draw->PushClipRect(a, b, true);
                            if (childItem) {
                                draw->AddRect(a, b, IM_COL32(95, 125, 150, 120), 4);
                            }
                            if (grid_) {
                                fileBadge(file,
                                          ImVec2((a.x + b.x - iconSize_) * .5f, a.y + 4),
                                          folderItem,
                                          thumbnail,
                                          iconSize_,
                                          thumbnailFlip);
                            }
                            const auto text = ImGui::CalcTextSize(display.c_str());
                            draw->AddText(
                                ImVec2(grid_ ? (a.x + b.x - text.x) * .5f
                                             : a.x + ImGui::GetStyle().FramePadding.x,
                                       grid_ ? a.y + iconSize_ + 10 : (a.y + b.y - text.y) * .5f),
                                ImGui::GetColorU32(ImGuiCol_Text),
                                display.c_str());
                            draw->PopClipRect();
                        }
                        bool toggleGroup = false;
                        if (expandable) {
                            const ImVec2 center{itemMax.x - 10, itemMin.y + 12};
                            auto* draw = ImGui::GetWindowDrawList();
                            if (expandedModels_.count(file)) {
                                draw->AddTriangleFilled({center.x - 5, center.y - 3},
                                                        {center.x + 5, center.y - 3},
                                                        {center.x, center.y + 4},
                                                        IM_COL32_WHITE);
                            } else {
                                draw->AddTriangleFilled({center.x - 3, center.y - 5},
                                                        {center.x - 3, center.y + 5},
                                                        {center.x + 4, center.y},
                                                        IM_COL32_WHITE);
                            }
                            const auto mouse = ImGui::GetIO().MousePos;
                            toggleGroup =
                                clicked && mouse.x >= itemMax.x - 24 && mouse.y < itemMin.y + 26;
                            if (toggleGroup) {
                                if (!expandedModels_.erase(file)) {
                                    expandedModels_.insert(file);
                                }
                            }
                        }
                        if (clicked && !toggleGroup) {
                            selectAsset(file,
                                        visibleFiles,
                                        ImGui::GetIO().KeyCtrl,
                                        ImGui::GetIO().KeyShift);
                            if (!folderItem &&
                                (AssetManager::extension(file) == ".luau" ||
                                 AssetManager::extension(file) == ".lua" ||
                                 AssetManager::extension(file) == ".ls" ||
                                 AssetManager::extension(file) == ".rml" ||
                                 AssetManager::extension(file) == ".rcss") &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editScriptRequest = file;
                            }
                            if (!folderItem && AssetManager::extension(file) == ".leanim" &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editAnimationRequest = file;
                            }
                            if (!folderItem && AssetManager::extension(file) == ".controller" &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editAnimatorRequest = file;
                            }
                            if (!folderItem && ImGui::IsMouseDoubleClicked(0) &&
                                (modelAsset(file) || textureAsset(file) || materialAsset(file) ||
                                 cubemapAsset(file))) {
                                assetViewerRequest = file;
                            }
                            if (!folderItem && AssetManager::extension(file) == ".prefab" &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editPrefabRequest = file;
                            }
                            if (folderItem && ImGui::IsMouseDoubleClicked(0)) {
                                currentFolder = file;
                                clearAssetSelection();
                            }
                        }
                        if (!folderItem && modelAsset(file) &&
                            ImGui::BeginPopupContextItem("Model actions")) {
                            if (!folderItem &&
                                (modelAsset(file) || textureAsset(file) || materialAsset(file) ||
                                 cubemapAsset(file)) &&
                                ImGui::MenuItem("Open viewer")) {
                                assetViewerRequest = file;
                            }

                            focusAsset(file);
                            if (ImGui::MenuItem(folderItem ? "Open folder location"
                                                           : "Open asset location")) {
                                try {
                                    openLocation(assetContainerPath(assets.resolve(file)));
                                } catch (const std::exception& e) {
                                    assets.error = e.what();
                                }
                            }
                            ImGui::Separator();
                            if (editable &&
                                ImGui::MenuItem(
                                    "Copy", "Ctrl+C", false, !selectionFiles().empty())) {
                                copySelected(false);
                            }
                            if (editable &&
                                ImGui::MenuItem(
                                    "Move (Cut)", "Ctrl+X", false, !selectionFiles().empty())) {
                                copySelected(true);
                            }
                            if (ImGui::MenuItem("Instantiate in level")) {
                                spawnModelRequest = file;
                            }
                            ImGui::EndPopup();
                        }
                        if (!folderItem && AssetManager::extension(file) == ".prefab" &&
                            ImGui::BeginPopupContextItem("Prefab actions")) {
                            focusAsset(file);
                            if (ImGui::MenuItem(folderItem ? "Open folder location"
                                                           : "Open asset location")) {
                                try {
                                    openLocation(assetContainerPath(assets.resolve(file)));
                                } catch (const std::exception& e) {
                                    assets.error = e.what();
                                }
                            }
                            ImGui::Separator();
                            if (ImGui::MenuItem("Edit Prefab", nullptr, false, editable)) {
                                editPrefabRequest = file;
                            }
                            if (editable &&
                                ImGui::MenuItem(
                                    "Copy", "Ctrl+C", false, !selectionFiles().empty())) {
                                copySelected(false);
                            }
                            if (editable &&
                                ImGui::MenuItem(
                                    "Move (Cut)", "Ctrl+X", false, !selectionFiles().empty())) {
                                copySelected(true);
                            }
                            if (ImGui::MenuItem("Instantiate in level")) {
                                spawnPrefabRequest = file;
                            }
                            ImGui::EndPopup();
                        }
                        if (ImGui::BeginDragDropSource()) {
                            if (!selectedAssets_.count(file)) {
                                focusAsset(file);
                            }
                            dragPaths_ = selectionFiles();
                            dragRoot_ = assets.root;
                            ImGui::SetDragDropPayload("ASSET_PATH", file.c_str(), file.size() + 1);
                            fileIcon(file);
                            ImGui::Text("%zu asset(s): %s",
                                        dragPaths_.size(),
                                        ImGui::GetIO().KeyCtrl ? "Copy" : "Move (Ctrl to copy)");
                            ImGui::TextUnformatted(file.c_str());
                            ImGui::EndDragDropSource();
                        }
                        if (embeddedAsset(file) && materialAsset(file) &&
                            ImGui::BeginPopupContextItem("Packed material actions")) {
                            if (ImGui::MenuItem("Open viewer")) {
                                assetViewerRequest = file;
                            }
                            ImGui::EndPopup();
                        }
                        if (embeddedAsset(file) && textureAsset(file) &&
                            ImGui::BeginPopupContextItem("Packed texture actions")) {
                            if (!folderItem &&
                                (modelAsset(file) || textureAsset(file) || materialAsset(file) ||
                                 cubemapAsset(file)) &&
                                ImGui::MenuItem("Open viewer")) {
                                assetViewerRequest = file;
                            }

                            if (ImGui::MenuItem("Copy texture to Assets folder...",
                                                nullptr,
                                                false,
                                                editable && !extractPicker_.pending())) {
                                extractingTexture_ = file;
                                extractPicker_.chooseExportPath(window, true, nullptr, 0);
                            }
                            ImGui::EndPopup();
                        }
                        if (!editable && !embeddedAsset(file) && !modelAsset(file) &&
                            (textureAsset(file) || materialAsset(file) || cubemapAsset(file)) &&
                            ImGui::BeginPopupContextItem("View asset")) {
                            if (ImGui::MenuItem("Open viewer")) {
                                assetViewerRequest = file;
                            }
                            ImGui::EndPopup();
                        }
                        if (editable && !embeddedAsset(file) &&
                            ImGui::BeginPopupContextItem("Asset actions")) {
                            if (!folderItem &&
                                (modelAsset(file) || textureAsset(file) || materialAsset(file) ||
                                 cubemapAsset(file)) &&
                                ImGui::MenuItem("Open viewer")) {
                                assetViewerRequest = file;
                            }

                            focusAsset(file);
                            if (ImGui::MenuItem(folderItem ? "Open folder location"
                                                           : "Open asset location")) {
                                try {
                                    openLocation(assetContainerPath(assets.resolve(file)));
                                } catch (const std::exception& e) {
                                    assets.error = e.what();
                                }
                            }
                            ImGui::Separator();
                            if (!folderItem && AssetManager::extension(file) == ".leanim" &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editAnimationRequest = file;
                            }
                            if (!folderItem && AssetManager::extension(file) == ".controller" &&
                                ImGui::IsMouseDoubleClicked(0)) {
                                editAnimatorRequest = file;
                            }

                            if (!folderItem &&
                                (AssetManager::extension(file) == ".luau" ||
                                 AssetManager::extension(file) == ".lua" ||
                                 AssetManager::extension(file) == ".ls") &&
                                ImGui::MenuItem("Edit script")) {
                                editScriptRequest = file;
                            }
                            if (!folderItem &&
                                (AssetManager::extension(file) == ".rml" ||
                                 AssetManager::extension(file) == ".rcss") &&
                                ImGui::MenuItem("Edit UI asset")) {
                                editScriptRequest = file;
                            }
                            if (!folderItem &&
                                (AssetManager::extension(file) == ".luau" ||
                                 AssetManager::extension(file) == ".lua" ||
                                 AssetManager::extension(file) == ".ls") &&
                                ImGui::MenuItem("Attach Script to selected object",
                                                nullptr,
                                                false,
                                                editable && world.alive(selectedObject))) {
                                attachScript(world, selectedObject, file);
                            }
                            if (ImGui::MenuItem(
                                    "Copy", "Ctrl+C", false, !selectionFiles().empty())) {
                                copySelected(false);
                            }
                            if (ImGui::MenuItem(
                                    "Move (Cut)", "Ctrl+X", false, !selectionFiles().empty())) {
                                copySelected(true);
                            }
                            if (folderItem && ImGui::MenuItem("Paste into folder",
                                                              "Ctrl+V",
                                                              false,
                                                              !clipboardPath_.empty())) {
                                pasteFolder_ = file;
                                pasteRequested_ = true;
                            }
                            if (ImGui::MenuItem(
                                    "Rename...", "F2", false, selectedAssets_.size() <= 1)) {
                                focusAsset(file);
                                if (!folderItem && AssetManager::extension(file) == ".leanim" &&
                                    ImGui::IsMouseDoubleClicked(0)) {
                                    editAnimationRequest = file;
                                }
                                if (!folderItem && AssetManager::extension(file) == ".controller" &&
                                    ImGui::IsMouseDoubleClicked(0)) {
                                    editAnimatorRequest = file;
                                }
                                renameRequested_ = true;
                            }
                            if (ImGui::MenuItem(
                                    "Move to Trash", "Del", false, selectedAssets_.size() <= 1)) {
                                focusAsset(file);
                                if (!folderItem && AssetManager::extension(file) == ".leanim" &&
                                    ImGui::IsMouseDoubleClicked(0)) {
                                    editAnimationRequest = file;
                                }
                                if (!folderItem && AssetManager::extension(file) == ".controller" &&
                                    ImGui::IsMouseDoubleClicked(0)) {
                                    editAnimatorRequest = file;
                                }
                                deleteRequested_ = true;
                            }
                            ImGui::EndPopup();
                        }
                        if (audioAsset(file) && (itemHovered || preview.playing(file))) {
                            const auto cursor = ImGui::GetCursorScreenPos();
                            const bool active = preview.playing(file);
                            ImVec2 position(itemMax.x - 26, itemMin.y + 2);
                            ImGui::SetCursorScreenPos(position);
                            if (ImGui::InvisibleButton("##preview", ImVec2(24, 24))) {
                                preview.toggle(assets, file);
                            }
                            auto* draw = ImGui::GetWindowDrawList();
                            draw->AddRectFilled(position,
                                                ImVec2(position.x + 24, position.y + 24),
                                                IM_COL32(40, 50, 65, 240),
                                                3);
                            if (active) {
                                draw->AddRectFilled(ImVec2(position.x + 7, position.y + 7),
                                                    ImVec2(position.x + 17, position.y + 17),
                                                    IM_COL32_WHITE);
                            } else {
                                draw->AddTriangleFilled(ImVec2(position.x + 8, position.y + 5),
                                                        ImVec2(position.x + 8, position.y + 19),
                                                        ImVec2(position.x + 19, position.y + 12),
                                                        IM_COL32_WHITE);
                            }
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip(active ? "Stop preview" : "Play preview");
                            }
                            ImGui::SetCursorScreenPos(cursor);
                            // Submit an item after restoring layout: ImGui 1.92 rejects
                            // SetCursorScreenPos extending a child/table without an item.
                            ImGui::Dummy(ImVec2(0, 0));
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
                // Cover the browser child, including blank space, as a hierarchy drop target.
                if (editable &&
                    ImGui::BeginDragDropTargetCustom(ImGui::GetCurrentWindow()->InnerRect,
                                                     ImGui::GetID("PrefabDrop"))) {
                    acceptAssetDrop(currentFolder);
                    if (const auto* payload = ImGui::AcceptDragDropPayload("LEVEL_OBJECT")) {
                        prefabCreation = *static_cast<const Entity*>(payload->Data);
                    }
                    ImGui::EndDragDropTarget();
                }
                if (editable &&
                    ImGui::BeginPopupContextWindow("Assets empty actions",
                                                   ImGuiPopupFlags_MouseButtonRight |
                                                       ImGuiPopupFlags_NoOpenOverItems)) {
                    if (ImGui::MenuItem("Paste", "Ctrl+V", false, !clipboardPath_.empty())) {
                        pasteFolder_ = currentFolder;
                        pasteRequested_ = true;
                    }
                    if (ImGui::MenuItem("New Folder")) {
                        createFolder();
                    }
                    if (ImGui::BeginMenu("Create")) {
                        if (ImGui::MenuItem("Cubemap (.cubemap)")) {
                            try {
                                auto path =
                                    (std::filesystem::path(currentFolder) / "Cubemap.cubemap")
                                        .generic_string();
                                for (unsigned n = 2; std::filesystem::exists(assets.resolve(path));
                                     ++n) {
                                    path = (std::filesystem::path(currentFolder) /
                                            ("Cubemap_" + std::to_string(n) + ".cubemap"))
                                               .generic_string();
                                }
                                saveCubemap(assets, path, CubemapAsset{});
                                listingUntil_ = 0;
                                selected = path;
                                editCubemapRequest = path;
                            } catch (const std::exception& e) {
                                assets.error = e.what();
                            }
                        }
                        if (ImGui::MenuItem("Material (.mat)")) {
                            try {
                                selected = createMaterial(assets, currentFolder);
                                listingUntil_ = 0;
                            } catch (const std::exception& e) {
                                assets.error = e.what();
                            }
                        }

                        if (ImGui::MenuItem("Luau (.luau)")) {
                            createFile(".luau");
                        }
                        if (ImGui::MenuItem("RML document (.rml)")) {
                            createFile(".rml");
                        }
                        if (ImGui::MenuItem("RCSS stylesheet (.rcss)")) {
                            createFile(".rcss");
                        }
                        if (ImGui::MenuItem("Text file (.txt)")) {
                            createFile(".txt");
                        }
                        ImGui::EndMenu();
                    }
                    ImGui::EndPopup();
                }
                if (shortcutFocus && !selected.empty()) {
                    if (selectedAssets_.size() <= 1 && ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
                        renameRequested_ = true;
                    }
                    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                        copySelected(false);
                    }
                    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X, false)) {
                        copySelected(true);
                    }
                    if (selectedAssets_.size() <= 1 &&
                        ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
                        deleteRequested_ = true;
                    }
                }
                if (shortcutFocus && ImGui::GetIO().KeyCtrl &&
                    ImGui::IsKeyPressed(ImGuiKey_V, false)) {
                    pasteFolder_ = currentFolder;
                    pasteRequested_ = true;
                }
                if (selectedAssets_.size() > 1) {
                    renameRequested_ = deleteRequested_ = false;
                }
                if (!editable) {
                    pasteRequested_ = renameRequested_ = deleteRequested_ = false;
                } else if (embeddedAsset(selected)) {
                    renameRequested_ = deleteRequested_ = false;
                }
                if (pasteRequested_) {
                    pasteRequested_ = false;
                    try {
                        pasteAssets(world, pasteFolder_);
                    } catch (const std::exception& e) {
                        assets.error = e.what();
                    }
                }
                if (renameRequested_) {
                    std::snprintf(rename_,
                                  sizeof(rename_),
                                  "%s",
                                  (std::filesystem::is_directory(assets.resolve(selected))
                                       ? std::filesystem::path(selected).filename()
                                       : std::filesystem::path(selected).stem())
                                      .string()
                                      .c_str());
                    ImGui::SetNextWindowPos(ImGui::GetMousePos(), ImGuiCond_Appearing);
                    ImGui::OpenPopup("Rename asset");
                    renameRequested_ = false;
                    renameFocus_ = true;
                }
                if (deleteRequested_) {
                    deleteRequested_ = false;
                    if (history && !selected.empty()) {
                        try {
                            startTrashDelete(selected);
                        } catch (const std::exception& e) {
                            assets.error = e.what();
                        }
                    } else {
                        assets.error = "Asset deletion requires editor history";
                    }
                }
                if (permanentDeletePopupPending_) {
                    permanentDeletePopupPending_ = false;
                    ImGui::OpenPopup("Permanently delete folder?");
                }
                if (ImGui::BeginPopupModal(
                        "Permanently delete folder?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::TextWrapped(
                        "Could not move this folder to the bin. Permanently delete it and ALL its contents instead? This cannot be undone.");
                    ImGui::TextUnformatted(permanentDelete_.c_str());
                    ImGui::BeginDisabled(!editable || permanentRoot_ != assets.root);
                    if (ImGui::Button("Permanently delete")) {
                        try {
                            if (permanentDelete_.empty() || embeddedAsset(permanentDelete_)) {
                                throw std::runtime_error("Invalid folder");
                            }
                            startPermanentDelete(permanentDelete_);
                            ImGui::CloseCurrentPopup();
                        } catch (const std::exception& e) {
                            assets.error = e.what();
                        }
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel")) {
                        permanentDelete_.clear();
                        permanentRoot_.clear();
                        permanentDeletePopupPending_ = false;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
                if (editable &&
                    ImGui::BeginPopup("Rename asset", ImGuiWindowFlags_AlwaysAutoResize)) {
                    if (renameFocus_) {
                        ImGui::SetKeyboardFocusHere();
                        renameFocus_ = false;
                    }
                    const bool renameEnter = ImGui::InputText(
                        "Name",
                        rename_,
                        sizeof(rename_),
                        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                    if (ImGui::Button("Rename") || renameEnter) {
                        try {
                            renameSelected(world, rename_);
                            ImGui::CloseCurrentPopup();
                        } catch (const std::exception& e) {
                            assets.error = e.what();
                        }
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::EndPopup();
                }
            } catch (const std::exception& e) {
                assets.error = e.what();
            }
            ImGui::EndChild();
            ImGui::SetCursorPosX(
                std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - 360));
            ImGui::SetNextItemWidth(std::max(45.f, (ImGui::GetContentRegionAvail().x - 80) * .5f));
            ImGui::SliderFloat("##IconSize", &iconSize_, 20, 96, "Icons %.0f");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Asset icon size (grid and list)");
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!grid_);
            ImGui::SetNextItemWidth(
                std::min(140.f, std::max(40.f, ImGui::GetContentRegionAvail().x - 80)));
            ImGui::SliderFloat("##GridSpacing", &gridSpacing_, 0, 64, "Spacing %.0f");
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Grid spacing (grid view only)");
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetCursorPosX(
                std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - 60));
            for (int mode = 0; mode < 2; ++mode) {
                if (mode) {
                    ImGui::SameLine();
                }
                ImGui::PushID(mode);
                auto pos = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("View mode", ImVec2(26, 26))) {
                    grid_ = mode == 1;
                }
                auto* draw = ImGui::GetWindowDrawList();
                const auto color = ImGui::GetColorU32(
                    (grid_ == (mode == 1)) ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled);
                if (mode) {
                    for (int y = 0; y < 2; ++y) {
                        for (int x = 0; x < 2; ++x) {
                            draw->AddRect(ImVec2(pos.x + 5 + x * 9, pos.y + 6 + y * 9),
                                          ImVec2(pos.x + 11 + x * 9, pos.y + 11 + y * 9),
                                          color);
                        }
                    }
                } else {
                    for (int y = 0; y < 3; ++y) {
                        draw->AddLine(ImVec2(pos.x + 5, pos.y + 6 + y * 6),
                                      ImVec2(pos.x + 22, pos.y + 6 + y * 6),
                                      color,
                                      2);
                    }
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip(mode ? "Grid view" : "List view");
                }
                ImGui::PopID();
            }
            if (ImGui::GetTime() < errorUntil_ &&
                ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
                ImGui::TextColored(ImVec4(1, .25f, .25f, 1), "%s", transientError_.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        ImGui::End();
    }

  private:
    static std::vector<TrashFile> collectTrashReceipts(const AssetManager& manager,
                                                       const std::string& selected,
                                                       bool includeModelOwned) {
        if (selected.empty() || embeddedAsset(selected)) {
            throw std::runtime_error("Invalid asset");
        }
        std::vector<TrashFile> receipts;
        receipts.emplace_back(manager.resolve(selected));
        if (!includeModelOwned || !modelAsset(selected)) {
            return receipts;
        }
        try {
            const auto docOwner = modelMetadata(manager, selected);
            const auto& doc = *docOwner;
            if (!doc.contains("embeddedAssets") && doc.contains("subAssets") &&
                doc["subAssets"].is_array() && doc["subAssets"].size() <= 10000) {
                std::set<std::string> included;
                for (const auto& value : doc["subAssets"]) {
                    const auto child = value.get<std::string>();
                    if (child != selected && included.insert(child).second &&
                        std::filesystem::path(child).parent_path() ==
                            std::filesystem::path(selected).parent_path() &&
                        std::filesystem::path(child).filename().string().find("__") !=
                            std::string::npos &&
                        std::filesystem::is_regular_file(manager.resolve(child))) {
                        receipts.emplace_back(manager.resolve(child));
                    }
                }
            }
            std::string owned = doc.value("dataFolder", std::string{});
            if (owned.empty() && doc.value("version", 0) == 2 && doc.contains("parts") &&
                !doc["parts"].empty()) {
                const auto part = std::filesystem::path(doc["parts"][0].at("mesh").get<std::string>());
                const auto candidate = part.parent_path();
                const auto parent = std::filesystem::path(selected).parent_path();
                if (candidate.parent_path() == parent &&
                    candidate.filename().string().rfind(
                        std::filesystem::path(selected).stem().string() + "_data",
                        0) == 0) {
                    owned = candidate.generic_string();
                }
            }
            if (!owned.empty() && std::filesystem::is_directory(manager.resolve(owned)) &&
                std::filesystem::path(owned).parent_path() ==
                    std::filesystem::path(selected).parent_path() &&
                !std::filesystem::path(owned).filename().empty() && owned != selected) {
                // Only remove a generated folder when every declared part belongs
                // to it; never trust an arbitrary directory in a damaged manifest.
                bool ownsParts = doc.contains("parts") && doc["parts"].is_array() &&
                                 !doc["parts"].empty();
                if (ownsParts) {
                    for (const auto& part : doc["parts"]) {
                        const auto mesh = part.at("mesh").get<std::string>();
                        ownsParts &= mesh.rfind(owned + "/", 0) == 0;
                    }
                }
                if (ownsParts) {
                    receipts.emplace_back(manager.resolve(owned));
                }
            }
        } catch (const std::exception&) {
            // A damaged model can still be deleted; preserve any individually
            // validated generated assets found before parsing failed.
        }
        return receipts;
    }
    static bool trashDestinationExists(const TrashFile& receipt) {
        return receipt.movedToTrash;
    }
    static void publishTrashChanges(const std::vector<TrashFile>& receipts,
                                    const std::filesystem::path& root) {
        const auto absoluteRoot = std::filesystem::absolute(root);
        for (const auto& receipt : receipts) {
            AssetChanges::publish(
                root, receipt.original.lexically_relative(absoluteRoot).generic_string());
        }
    }
    static void applyTrashTransition(std::vector<TrashFile>& receipts,
                                     const std::filesystem::path& root,
                                     bool redo) {
        if (redo) {
            std::size_t done = 0;
            try {
                for (auto& receipt : receipts) {
                    receipt.remove();
                    ++done;
                }
            } catch (...) {
                while (done) {
                    receipts[--done].restore();
                }
                throw;
            }
        } else {
            std::size_t done = 0;
            try {
                for (auto it = receipts.rbegin(); it != receipts.rend(); ++it) {
                    it->restore();
                    ++done;
                }
            } catch (...) {
                for (std::size_t i = receipts.size() - done; i < receipts.size(); ++i) {
                    receipts[i].remove();
                }
                throw;
            }
        }
        publishTrashChanges(receipts, root);
    }
    static DeleteResult runTrashDelete(AssetManager manager,
                                       std::string path,
                                       bool includeModelOwned) {
        DeleteResult result;
        result.kind = DeleteKind::Trash;
        result.root = manager.root;
        result.path = path;
        try {
            const auto primary = manager.resolve(path);
            result.directory = std::filesystem::is_directory(primary) &&
                               !std::filesystem::is_symlink(primary);
            result.receipts = collectTrashReceipts(manager, path, includeModelOwned);
            std::size_t done = 0;
            try {
                for (auto& receipt : result.receipts) {
                    receipt.remove();
                    ++done;
                }
                result.success = true;
                result.selectedMoved = done > 0 && result.receipts.front().original == primary;
            } catch (const std::exception& e) {
                std::string rollbackError;
                while (done) {
                    try {
                        result.receipts[--done].restore();
                    } catch (const std::exception& restoreError) {
                        if (!rollbackError.empty()) {
                            rollbackError += "; ";
                        }
                        rollbackError += restoreError.what();
                    }
                }
                std::vector<TrashFile> remaining;
                for (const auto& receipt : result.receipts) {
                    if (trashDestinationExists(receipt)) {
                        remaining.push_back(receipt);
                        result.selectedMoved |= receipt.original == primary;
                    }
                }
                result.receipts = std::move(remaining);
                result.error = e.what();
                if (!rollbackError.empty()) {
                    result.error += "; rollback incomplete: " + rollbackError;
                }
            }
        } catch (const std::exception& e) {
            result.error = e.what();
        } catch (...) {
            result.error = "Asset deletion failed with an unknown error";
        }
        return result;
    }
    static DeleteResult runPermanentDelete(AssetManager manager, std::string path) {
        DeleteResult result;
        result.kind = DeleteKind::Permanent;
        result.root = manager.root;
        result.path = path;
        try {
            if (path.empty() || embeddedAsset(path)) {
                throw std::runtime_error("Invalid folder");
            }
            const auto folder = manager.resolve(path);
            if (folder == std::filesystem::weakly_canonical(manager.root) ||
                !std::filesystem::is_directory(folder) || std::filesystem::is_symlink(folder)) {
                throw std::runtime_error("Folder changed; deletion cancelled");
            }
            result.directory = true;
            std::filesystem::remove_all(folder);
            result.success = true;
        } catch (const std::exception& e) {
            result.error = e.what();
        } catch (...) {
            result.error = "Permanent deletion failed with an unknown error";
        }
        return result;
    }
    void startTrashDelete(const std::string& path, bool includeModelOwned = true) {
        if (busy()) {
            throw std::runtime_error("Another asset operation is still running");
        }
        const AssetManager snapshot = assets;
        auto job = std::async(std::launch::async, [snapshot, path, includeModelOwned] {
            return runTrashDelete(snapshot, path, includeModelOwned);
        });
        deletingPath_ = path;
        deletingRoot_ = assets.root;
        deletingKind_ = DeleteKind::Trash;
        deleteJob_ = std::move(job);
        preview.stop();
    }
    void startPermanentDelete(const std::string& path) {
        if (busy()) {
            throw std::runtime_error("Another asset operation is still running");
        }
        const AssetManager snapshot = assets;
        auto job = std::async(std::launch::async, [snapshot, path] {
            return runPermanentDelete(snapshot, path);
        });
        deletingPath_ = path;
        deletingRoot_ = assets.root;
        deletingKind_ = DeleteKind::Permanent;
        deleteJob_ = std::move(job);
        permanentDeletePopupPending_ = false;
    }
    void createFolder() {
        try {
            selected = assets.createFolder(currentFolder);
            listingUntil_ = 0;
        } catch (const std::exception& e) {
            assets.error = e.what();
        }
    }
    void createFile(const std::string& extension) {
        try {
            const auto prefix = std::filesystem::path(currentFolder);
            const std::string stem = extension == ".luau"   ? "NewScript"
                                     : extension == ".rml" ? "NewCanvas"
                                     : extension == ".rcss" ? "NewStylesheet"
                                                             : "NewText";
            auto name = (prefix / (stem + extension)).generic_string();
            int n = 2;
            while (std::filesystem::exists(assets.resolve(name))) {
                if (n > 10000) {
                    throw std::runtime_error("Cannot allocate a unique text asset name");
                }
                name = (prefix / (stem + " (" + std::to_string(n++) + ")" + extension))
                           .generic_string();
            }
            std::filesystem::create_directories(assets.resolve(name).parent_path());
            std::ofstream out(assets.resolve(name));
            if (!out) {
                throw std::runtime_error("Cannot create text asset");
            }
            if (extension == ".luau") {
                out << R"luau(speed = 3

function onStart()
    print("Luau started")
end

function onUpdate(dt)
    self:translate(speed * dt, 0, 0)
end
)luau";
            } else if (extension == ".rml") {
                out << R"rml(<rml>
  <head>
    <title>New Canvas</title>
  </head>
  <body>
    <div class="hud">
      <h1>Canvas UI</h1>
      <button>Continue</button>
    </div>
  </body>
</rml>
)rml";
            } else if (extension == ".rcss") {
                out << R"rcss(body {
  margin: 0;
  font-family: Roboto;
  color: #ffffff;
}

.hud {
  position: absolute;
  left: 32px;
  top: 28px;
  padding: 18px 24px;
  background-color: #18253dee;
}

button:hover {
  background-color: #367bb8;
}
)rcss";
            }
            out.close();
            if (!out) {
                throw std::runtime_error("Cannot save text asset");
            }
            selected = name;
            listingUntil_ = 0;
            if (extension == ".rml" || extension == ".rcss") {
                editScriptRequest = name;
            }
        } catch (const std::exception& e) {
            assets.error = e.what();
        }
    }

    char rename_[256]{};
    float gridSpacing_ = 0, iconSize_ = 60;
    std::string permanentDelete_;
    std::filesystem::path permanentRoot_;
    bool renameRequested_ = false, deleteRequested_ = false, grid_ = true, renameFocus_ = false;
};
