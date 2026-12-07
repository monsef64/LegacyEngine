#pragma once
#include "models/model_import.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

// SDL selects the platform dialog backend; no custom file browser or fallback.
class ProjectDialog {
  public:
    struct Filter {
        const char* name;
        const char* pattern;
    };
    struct Result {
        bool saving = false;
        std::string path, error;
        std::vector<std::string> paths;
    };
    ProjectDialog() {
        instances().push_back(this);
    }
    ~ProjectDialog() {
        auto& list = instances();
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
    }
    ProjectDialog(const ProjectDialog&) = delete;
    ProjectDialog& operator=(const ProjectDialog&) = delete;
    bool pending() const {
        return busy_;
    }
    void openRecent(const std::string& path) {
        if (!busy_) {
            result_ = Result{false, path, {}};
        }
    }
    void show(SDL_Window* window, bool saving, const std::string& path) {
        static const Filter filters[]{{"LegacyEngine project", "legacy"}};
        parent_ = window;
        begin(saving, false, false, filters, 1, path);
    }
    void showImport(SDL_Window* window) {
        const std::string extensions = modelImportExtensions();
        const Filter filters[]{{"3D Models", extensions.c_str()},
                               {"glTF / GLB", "gltf;glb"},
                               {"Model3D", "m3d"},
                               {"MagicaVoxel", "vox"},
                               {"Wavefront OBJ", "obj"},
                               {"LegacyEngine Mesh", "lemesh"},
                               {"Script", "luau;lua;ls"},
                               {"Images", "png;jpg;jpeg;bmp;tga;hdr;lehdr;letex"},
                               {"Audio", "wav;mp3;ogg;flac"},
                               {"All files", "*"}};
        parent_ = window;
        begin(false, false, true, filters, int(std::size(filters)), {});
    }
    void showImportDirectory(SDL_Window* window) {
        parent_ = window;
        begin(false, true, true, nullptr, 0, {});
    }
    void chooseExportPath(SDL_Window* window, bool folder, const Filter* filters, int count) {
        parent_ = window;
        begin(false, folder, false, filters, count, {});
    }
    std::optional<Result> poll() {
        pollNative();
        if (!result_) {
            return {};
        }
        auto result = std::move(result_);
        result_.reset();
        busy_ = false;
        return result;
    }
    static void drawAll() {
        for (auto* picker : instances()) {
            picker->pollNative();
        }
    }

  private:
    struct OwnedFilter {
        std::string name, pattern;
    };
    struct NativeRequest {
        std::mutex mutex;
        bool done = false;
        Result result;
        std::vector<OwnedFilter> owned;
        std::vector<SDL_DialogFileFilter> filters;
        std::string initial;
    };
    std::shared_ptr<NativeRequest> native_;
    static void SDLCALL nativeComplete(void* userdata, const char* const* files, int) {
        // Owns a shared request, never a ProjectDialog*. Safe if its tool/editor
        // window was destroyed while the OS dialog was still outstanding.
        std::unique_ptr<std::shared_ptr<NativeRequest>> token(
            static_cast<std::shared_ptr<NativeRequest>*>(userdata));
        auto request = *token;
        std::lock_guard<std::mutex> lock(request->mutex);
        try {
            if (!files) {
                request->result.error = SDL_GetError();
            } else {
                for (auto file = files; *file; ++file) {
                    request->result.paths.emplace_back(*file);
                }
                if (!request->result.paths.empty()) {
                    request->result.path = request->result.paths.front();
                }
            }
        } catch (...) {
            request->result.error = "Cannot read native file picker result";
        }
        if (!files && request->result.error.empty()) {
            request->result.error = "Native file picker unavailable";
        }
        request->done = true;
    }
    void pollNative() {
        if (!native_) {
            return;
        }
        auto request = native_;
        {
            std::lock_guard<std::mutex> lock(request->mutex);
            if (!request->done) {
                return;
            }
            result_ = std::move(request->result);
        }
        native_.reset();
    }
    void beginNative() {
        native_ = std::make_shared<NativeRequest>();
        native_->result.saving = saving_;
        native_->owned = filters_;
        for (const auto& filter : native_->owned) {
            native_->filters.push_back({filter.name.c_str(), filter.pattern.c_str()});
        }
        native_->initial = initial_;
        auto* token = new std::shared_ptr<NativeRequest>(native_);
        auto* window = parent_;
        if (!window) {
            window = SDL_GetKeyboardFocus();
        }
        if (!window) {
            window = SDL_GL_GetCurrentWindow();
        }

        if (folder_) {
            SDL_ShowOpenFolderDialog(
                nativeComplete, token, window, native_->initial.c_str(), multiple_);
        } else if (saving_) {
            SDL_ShowSaveFileDialog(nativeComplete,
                                   token,
                                   window,
                                   native_->filters.data(),
                                   int(native_->filters.size()),
                                   native_->initial.c_str());
        } else {
            SDL_ShowOpenFileDialog(nativeComplete,
                                   token,
                                   window,
                                   native_->filters.data(),
                                   int(native_->filters.size()),
                                   native_->initial.c_str(),
                                   multiple_);
        }
    }
    SDL_Window* parent_ = nullptr;
    bool busy_ = false, saving_ = false, folder_ = false, multiple_ = false;
    std::string initial_;
    std::vector<OwnedFilter> filters_;
    std::optional<Result> result_;
    static std::vector<ProjectDialog*>& instances() {
        static std::vector<ProjectDialog*> list;
        return list;
    }
    void begin(bool saving,
               bool folder,
               bool multiple,
               const Filter* filters,
               int count,
               const std::string& initial) {
        if (busy_) {
            return;
        }
        busy_ = true;
        saving_ = saving;
        folder_ = folder;
        multiple_ = multiple;
        initial_ = initial;
        result_.reset();
        filters_.clear();
        for (int i = 0; i < count; ++i) {
            filters_.push_back({filters[i].name, filters[i].pattern});
        }
        beginNative();
    }
};
