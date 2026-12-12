#include "ui/canvas_renderer.hpp"

#include "assets/assets.hpp"
#include "editor_font.hpp"
#include "RmlUi_Platform_SDL.h"
#include "RmlUi_Renderer_GL3.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Types.h>
#include <glad/gl.h>
#include <stb_image.h>

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {
thread_local unsigned int currentRmlFramebuffer = 0;

constexpr std::size_t maxRmlFileBytes = 64u * 1024u * 1024u;
constexpr std::size_t maxRmlImagePixels = 16u * 1024u * 1024u;

struct RmlFile {
    std::vector<unsigned char> bytes;
    std::size_t cursor = 0;
};

class CanvasRmlFileInterface final : public Rml::FileInterface {
    const AssetManager* assets_ = nullptr;
    std::filesystem::path assetRoot_;
    std::set<std::string> openedPaths_;

  public:
    void setAssets(const AssetManager& assets) {
        if (assetRoot_ != assets.root) {
            assetRoot_ = assets.root;
            openedPaths_.clear();
        }
        assets_ = &assets;
    }

    const std::set<std::string>& openedPaths() const {
        return openedPaths_;
    }

    void clearOpenedPaths() {
        openedPaths_.clear();
    }

    Rml::FileHandle Open(const Rml::String& path) override {
        if (!assets_) {
            return Rml::FileHandle{};
        }
        std::string relative = path;
        if (relative.size() > 1 && relative.front() == '/' && relative[1] != '/') {
            relative.erase(relative.begin());
        }
        if (!uiAssetPathValid(relative)) {
            return Rml::FileHandle{};
        }
        if (openedPaths_.count(relative) || openedPaths_.size() < 4096) {
            openedPaths_.insert(relative);
        }
        try {
            const auto resolved = assets_->resolve(relative);
            auto file = std::make_unique<RmlFile>();
            file->bytes = readAssetBytes(resolved, maxRmlFileBytes);
            return reinterpret_cast<Rml::FileHandle>(file.release());
        } catch (const std::exception& error) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                        "RmlUi could not open UI asset '%s': %s",
                        path.c_str(),
                        error.what());
            return Rml::FileHandle{};
        } catch (...) {
            return Rml::FileHandle{};
        }
    }

    void Close(Rml::FileHandle handle) override {
        delete reinterpret_cast<RmlFile*>(handle);
    }

    size_t Read(void* buffer, size_t size, Rml::FileHandle handle) override {
        auto* file = reinterpret_cast<RmlFile*>(handle);
        if (!file || (!buffer && size != 0)) {
            return 0;
        }
        const auto remaining = file->bytes.size() - std::min(file->cursor, file->bytes.size());
        const auto count = std::min(size, remaining);
        if (count) {
            std::memcpy(buffer, file->bytes.data() + file->cursor, count);
            file->cursor += count;
        }
        return count;
    }

    bool Seek(Rml::FileHandle handle, long offset, int origin) override {
        auto* file = reinterpret_cast<RmlFile*>(handle);
        if (!file) {
            return false;
        }
        std::int64_t base = 0;
        if (origin == SEEK_CUR) {
            base = static_cast<std::int64_t>(file->cursor);
        } else if (origin == SEEK_END) {
            base = static_cast<std::int64_t>(file->bytes.size());
        } else if (origin != SEEK_SET) {
            return false;
        }
        const auto length = static_cast<std::int64_t>(file->bytes.size());
        const auto delta = static_cast<std::int64_t>(offset);
        if (delta < -base || delta > length - base) {
            return false;
        }
        file->cursor = static_cast<std::size_t>(base + delta);
        return true;
    }

    size_t Tell(Rml::FileHandle handle) override {
        const auto* file = reinterpret_cast<const RmlFile*>(handle);
        return file ? file->cursor : 0;
    }
};

class CanvasRmlSystemInterface final : public SystemInterface_SDL {
  public:
    void JoinPath(Rml::String& translatedPath,
                  const Rml::String& documentPath,
                  const Rml::String& path) override {
        // Preserve protocol-relative URLs so the asset-only file interface can
        // reject them instead of resolving //host/file inside the Assets folder.
        if (path.size() > 1 && path[0] == '/' && path[1] == '/') {
            translatedPath = path;
            return;
        }
        Rml::SystemInterface::JoinPath(translatedPath, documentPath, path);
    }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        if (type <= Rml::Log::LT_ASSERT) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RmlUi: %s", message.c_str());
        } else if (type == Rml::Log::LT_WARNING) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "RmlUi: %s", message.c_str());
        } else {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "RmlUi: %s", message.c_str());
        }
        return true;
    }
};

class CanvasRmlRenderInterface final : public RenderInterface_GL3 {
  public:
    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions,
                                   const Rml::String& source) override {
        Rml::FileInterface* files = Rml::GetFileInterface();
        if (!files) {
            return {};
        }
        const auto handle = files->Open(source);
        if (!handle) {
            return {};
        }
        const auto size = files->Length(handle);
        if (size == 0 || size > maxRmlFileBytes || size > std::size_t(INT_MAX)) {
            files->Close(handle);
            return {};
        }
        std::vector<unsigned char> encoded(size);
        const auto read = files->Read(encoded.data(), encoded.size(), handle);
        files->Close(handle);
        if (read != encoded.size()) {
            Rml::Log::Message(Rml::Log::LT_WARNING,
                              "RmlUi texture read was incomplete: %s",
                              source.c_str());
            return {};
        }

        int width = 0, height = 0, channels = 0;
        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(encoded.data(),
                                  static_cast<int>(encoded.size()),
                                  &width,
                                  &height,
                                  &channels,
                                  4),
            stbi_image_free);
        if (!pixels || width <= 0 || height <= 0 ||
            std::uint64_t(width) * std::uint64_t(height) > maxRmlImagePixels) {
            Rml::Log::Message(Rml::Log::LT_WARNING,
                              "RmlUi texture decode failed or exceeded size limits: %s",
                              source.c_str());
            return {};
        }

        const std::size_t pixelBytes = std::size_t(width) * std::size_t(height) * 4;
        for (std::size_t i = 0; i < pixelBytes; i += 4) {
            const auto alpha = pixels.get()[i + 3];
            for (std::size_t channel = 0; channel < 3; ++channel) {
                pixels.get()[i + channel] = static_cast<unsigned char>(
                    (unsigned(pixels.get()[i + channel]) * unsigned(alpha) + 127u) / 255u);
            }
        }

        dimensions = {width, height};
        return GenerateTexture(
            Rml::Span<const Rml::byte>(reinterpret_cast<const Rml::byte*>(pixels.get()), pixelBytes),
            dimensions);
    }
};

struct GlobalRml {
    CanvasRmlSystemInterface system;
    CanvasRmlFileInterface files;
    CanvasRmlRenderInterface renderer;
    std::size_t references = 0;
};

std::unique_ptr<GlobalRml> globalRml;
std::uint64_t nextContextId = 1;

bool initializeRml() {
    if (globalRml) {
        return true;
    }
    Rml::String message;
    if (!RmlGL3::Initialize(&message)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "RmlUi GL3 initialization failed: %s",
                     message.c_str());
        return false;
    }

    auto candidate = std::make_unique<GlobalRml>();
    Rml::SetSystemInterface(&candidate->system);
    Rml::SetRenderInterface(&candidate->renderer);
    Rml::SetFileInterface(&candidate->files);
    if (!Rml::Initialise()) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RmlUi core initialization failed");
        Rml::Shutdown();
        RmlGL3::Shutdown();
        return false;
    }

    const auto fontData = Rml::Span<const Rml::byte>(
        reinterpret_cast<const Rml::byte*>(editorFontData), sizeof(editorFontData));
    if (!Rml::LoadFontFace(fontData,
                           "Roboto",
                           Rml::Style::FontStyle::Normal,
                           Rml::Style::FontWeight::Normal,
                           true)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RmlUi could not load the embedded Roboto font");
        Rml::Shutdown();
        RmlGL3::Shutdown();
        return false;
    }
    globalRml = std::move(candidate);
    return true;
}

void releaseRml() {
    if (!globalRml || globalRml->references == 0) {
        return;
    }
    if (--globalRml->references == 0) {
        Rml::Shutdown();
        RmlGL3::Shutdown();
        globalRml.reset();
    }
}

void hashBytes(std::uint64_t& hash, const void* bytes, std::size_t size) {
    const auto* data = static_cast<const unsigned char*>(bytes);
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= data[i];
        hash *= 1099511628211ull;
    }
}
template <typename T>
void hashValue(std::uint64_t& hash, const T& value) {
    hashBytes(hash, &value, sizeof(value));
}
void hashString(std::uint64_t& hash, const std::string& value) {
    const auto size = value.size();
    hashValue(hash, size);
    hashBytes(hash, value.data(), value.size());
}

std::uint64_t documentSignature(const World& world,
                                const std::filesystem::path& assetRoot,
                                int targetWidth,
                                int targetHeight,
                                float layoutWidth,
                                float layoutHeight) {
    std::uint64_t hash = 14695981039346656037ull;
    hashString(hash, assetRoot.generic_string());
    hashValue(hash, targetWidth);
    hashValue(hash, targetHeight);
    hashValue(hash, layoutWidth);
    hashValue(hash, layoutHeight);
    world.eachReadOnly<Canvas>([&](Entity entity, const Canvas& canvas) {
        hashValue(hash, entity.index);
        hashValue(hash, entity.generation);
        hashValue(hash, canvas.enabled);
        hashString(hash, canvas.rml);
        hashString(hash, canvas.rcss);
    });
    return hash;
}

std::string htmlEscape(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        switch (c) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        case '\'':
            result += "&#39;";
            break;
        default:
            result += c;
            break;
        }
    }
    return result;
}

bool addCanvasStylesheet(std::string& markup, const std::string& stylesheet) {
    if (stylesheet.empty()) {
        return true;
    }
    const std::string link = "<link type=\"text/rcss\" href=\"/" + htmlEscape(stylesheet) +
                             "\" />";
    std::string lower(markup);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    auto findTag = [&](const std::string& tag, std::size_t begin = 0) {
        const std::string needle = "<" + tag;
        std::size_t at = begin;
        while ((at = lower.find(needle, at)) != std::string::npos) {
            const auto after = at + needle.size();
            if (after == lower.size() || lower[after] == '>' || lower[after] == '/' ||
                std::isspace(static_cast<unsigned char>(lower[after]))) {
                return at;
            }
            at = after;
        }
        return std::string::npos;
    };
    const auto closeHead = lower.find("</head");
    if (closeHead != std::string::npos) {
        const auto closeEnd = lower.find('>', closeHead + 6);
        if (closeEnd != std::string::npos) {
            markup.insert(closeHead, link);
            return true;
        }
    }
    const auto openHead = findTag("head");
    if (openHead != std::string::npos) {
        const auto openEnd = lower.find('>', openHead + 5);
        if (openEnd != std::string::npos && lower[openEnd - 1] != '/') {
            markup.insert(openEnd + 1, link);
            return true;
        }
    }
    const auto root = findTag("rml");
    if (root == std::string::npos) {
        return false;
    }
    const auto rootEnd = lower.find('>', root + 4);
    if (rootEnd == std::string::npos || lower[rootEnd - 1] == '/') {
        return false;
    }
    markup.insert(rootEnd + 1, "<head>" + link + "</head>");
    return true;
}

class RenderTargetScope {
    unsigned int previous_ = 0;

  public:
    explicit RenderTargetScope(unsigned int framebuffer) : previous_(currentRmlFramebuffer) {
        currentRmlFramebuffer = framebuffer;
    }
    ~RenderTargetScope() {
        currentRmlFramebuffer = previous_;
    }
};
} // namespace

extern "C" unsigned int legacyRmlUiTargetFramebuffer() {
    return currentRmlFramebuffer;
}

struct CanvasRuntime::Impl {
    GlobalRml* global = nullptr;
    Rml::Context* context = nullptr;
    std::vector<Rml::ElementDocument*> documents;
    std::string contextName;
    std::uint64_t signature = 0;
    std::uint64_t canvasAssetSignature = 0;
    std::filesystem::path watchedAssetRoot;
    std::chrono::steady_clock::time_point assetCheckAt{};
    int width = 0, height = 0;
    World* world = nullptr;
    const AssetManager* assets = nullptr;
    SDL_Window* window = nullptr;
    bool pointerInside = false;
    bool pointerCaptured = false;
    bool needsUpdate = true;

    ~Impl() {
        if (context && globalRml) {
            context->UnloadAllDocuments();
            context->Update();
            Rml::RemoveContext(contextName);
            context = nullptr;
            documents.clear();
        }
        if (global) {
            releaseRml();
            global = nullptr;
        }
    }

    bool hasVisibleCanvases(const World& targetWorld) const {
        bool result = false;
        targetWorld.eachReadOnly<Canvas>([&](Entity, const Canvas& canvas) {
            result = result || (canvas.enabled && !canvas.rml.empty() &&
                                canvasAssetPathValid(canvas.rml, ".rml"));
        });
        return result;
    }

    bool ensureContext(int targetWidth, int targetHeight) {
        if (!global) {
            if (!initializeRml()) {
                return false;
            }
            global = globalRml.get();
            ++global->references;
            contextName = "LegacyCanvas_" + std::to_string(nextContextId++);
            context = Rml::CreateContext(contextName,
                                         Rml::Vector2i(std::max(1, targetWidth),
                                                       std::max(1, targetHeight)),
                                         &global->renderer);
            if (!context) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RmlUi could not create Canvas context");
                releaseRml();
                global = nullptr;
                return false;
            }
            width = std::max(1, targetWidth);
            height = std::max(1, targetHeight);
            needsUpdate = true;
        }
        return context != nullptr;
    }

    std::uint64_t checkCanvasAssetFiles(World& targetWorld, const AssetManager& targetAssets) {
        const auto now = std::chrono::steady_clock::now();
        if (watchedAssetRoot == targetAssets.root &&
            now - assetCheckAt < std::chrono::milliseconds(300)) {
            return canvasAssetSignature;
        }
        watchedAssetRoot = targetAssets.root;
        assetCheckAt = now;
        std::uint64_t hash = 14695981039346656037ull;
        const bool packaged = bool(targetAssets.runtimeBacking());
        hashValue(hash, packaged);
        auto addAsset = [&](const std::string& path) {
            hashString(hash, path);
            if (path.empty() || packaged) {
                return;
            }
            try {
                const auto file = assetContainerPath(targetAssets.resolve(path));
                std::error_code error;
                const auto size = std::filesystem::file_size(file, error);
                const bool exists = !error;
                hashValue(hash, exists);
                if (exists) {
                    hashValue(hash, size);
                    const auto stamp = std::filesystem::last_write_time(file, error);
                    const bool hasStamp = !error;
                    hashValue(hash, hasStamp);
                    if (hasStamp) {
                        const auto ticks = stamp.time_since_epoch().count();
                        hashValue(hash, ticks);
                    }
                }
            } catch (...) {
                const bool exists = false;
                hashValue(hash, exists);
            }
        };
        targetWorld.eachReadOnly<Canvas>([&](Entity, const Canvas& canvas) {
            if (canvas.enabled) {
                addAsset(canvas.rml);
                addAsset(canvas.rcss);
            }
        });
        if (global) {
            for (const auto& path : global->files.openedPaths()) {
                addAsset(path);
            }
        }
        canvasAssetSignature = hash;
        return hash;
    }

    void loadCanvasDocuments(World& targetWorld, const AssetManager& targetAssets) {
        targetWorld.eachReadOnly<Canvas>([&](Entity entity, const Canvas& canvas) {
            if (!canvas.enabled || canvas.rml.empty()) {
                return;
            }
            try {
                if (!canvasAssetPathValid(canvas.rml, ".rml") ||
                    !canvasAssetPathValid(canvas.rcss, ".rcss")) {
                    throw std::runtime_error("Canvas expects project-relative .rml and .rcss assets");
                }
                const auto bytes = readAssetBytes(targetAssets.resolve(canvas.rml), maxRmlFileBytes);
                std::string markup(bytes.begin(), bytes.end());
                if (markup.find('\0') != std::string::npos) {
                    throw std::runtime_error("RML documents cannot contain NUL bytes");
                }
                if (!addCanvasStylesheet(markup, canvas.rcss)) {
                    throw std::runtime_error(
                        "The RML document has no <rml> root for the assigned stylesheet");
                }
                auto* loaded = context->LoadDocumentFromMemory(markup, canvas.rml);
                if (!loaded) {
                    throw std::runtime_error("RmlUi could not parse the assigned document");
                }
                loaded->Show();
                documents.push_back(loaded);
            } catch (const std::exception& error) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Canvas %u could not load '%s': %s",
                             unsigned(entity.index),
                             canvas.rml.c_str(),
                             error.what());
            } catch (...) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                             "Canvas %u could not load '%s'",
                             unsigned(entity.index),
                             canvas.rml.c_str());
            }
        });
    }

    void unloadDocuments() {
        if (context && !documents.empty()) {
            context->UnloadAllDocuments();
            documents.clear();
            needsUpdate = true;
            context->Update();
            Rml::Factory::ClearStyleSheetCache();
        }
        if (globalRml) {
            globalRml->files.clearOpenedPaths();
        }
        signature = 0;
    }

    void clear() {
        pointerInside = false;
        pointerCaptured = false;
        world = nullptr;
        assets = nullptr;
        unloadDocuments();
        if (context) {
            context->ProcessMouseLeave();
        }
    }

    bool prepare(World& targetWorld,
                 const AssetManager& targetAssets,
                 int targetWidth,
                 int targetHeight,
                 float targetLayoutWidth,
                 float targetLayoutHeight,
                 SDL_Window* targetWindow) {
        if (targetWidth <= 0 || targetHeight <= 0 || targetLayoutWidth <= 0 ||
            targetLayoutHeight <= 0) {
            return false;
        }
        world = &targetWorld;
        assets = &targetAssets;
        window = targetWindow ? targetWindow : window;
        if (!hasVisibleCanvases(targetWorld)) {
            if (context && pointerInside) {
                context->ProcessMouseLeave();
            }
            pointerInside = false;
            pointerCaptured = false;
            unloadDocuments();
            return false;
        }
        if (!ensureContext(targetWidth, targetHeight)) {
            return false;
        }
        global->files.setAssets(targetAssets);
        if (window) {
            global->system.SetWindow(window);
        }

        const auto newWidth = std::max(1, targetWidth);
        const auto newHeight = std::max(1, targetHeight);
        if (width != newWidth || height != newHeight) {
            width = newWidth;
            height = newHeight;
            context->SetDimensions(Rml::Vector2i(width, height));
            needsUpdate = true;
        }
        const float ratioX = float(width) / std::max(targetLayoutWidth, 1.f);
        const float ratioY = float(height) / std::max(targetLayoutHeight, 1.f);
        context->SetDensityIndependentPixelRatio(
            std::max(.1f, std::sqrt(std::max(.0001f, ratioX * ratioY))));

        auto nextSignature = documentSignature(
            targetWorld, targetAssets.root, width, height, targetLayoutWidth, targetLayoutHeight);
        const auto filesSignature = checkCanvasAssetFiles(targetWorld, targetAssets);
        hashValue(nextSignature, filesSignature);
        if (signature != nextSignature) {
            unloadDocuments();
            loadCanvasDocuments(targetWorld, targetAssets);
            signature = nextSignature;
            needsUpdate = true;
        }
        if (needsUpdate) {
            context->Update();
            needsUpdate = false;
        }
        return !documents.empty();
    }
};

CanvasRuntime::CanvasRuntime() = default;
CanvasRuntime::~CanvasRuntime() = default;
CanvasRuntime::CanvasRuntime(CanvasRuntime&&) noexcept = default;
CanvasRuntime& CanvasRuntime::operator=(CanvasRuntime&&) noexcept = default;

void CanvasRuntime::reset() {
    if (impl_) {
        impl_->clear();
    }
}

bool CanvasRuntime::capturesPointer(const World& world, bool inputEnabled) const {
    return inputEnabled && impl_ && impl_->context && impl_->world == &world &&
           (impl_->pointerCaptured || impl_->context->IsMouseInteracting());
}

bool CanvasRuntime::processEvent(World& world,
                                 const AssetManager& assets,
                                 SDL_Event& event,
                                 const CanvasInputTarget& target) {
    if (!target.window || target.width <= 0 || target.height <= 0 || target.layoutWidth <= 0 ||
        target.layoutHeight <= 0 || target.viewWidth <= 0 || target.viewHeight <= 0) {
        return false;
    }
    if (const auto* eventWindow = SDL_GetWindowFromEvent(&event);
        eventWindow && eventWindow != target.window) {
        return false;
    }
    if (!impl_) {
        impl_ = std::make_unique<Impl>();
    }
    if (!impl_->prepare(world,
                        assets,
                        target.width,
                        target.height,
                        target.layoutWidth,
                        target.layoutHeight,
                        target.window)) {
        return false;
    }
    auto* context = impl_->context;
    if (!context) {
        return false;
    }

    const bool isMotion = event.type == SDL_EVENT_MOUSE_MOTION;
    const bool isButtonDown = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    const bool isButtonUp = event.type == SDL_EVENT_MOUSE_BUTTON_UP;
    const bool isWheel = event.type == SDL_EVENT_MOUSE_WHEEL;
    const bool isMouse = isMotion || isButtonDown || isButtonUp || isWheel;
    const bool isKey = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
                       event.type == SDL_EVENT_TEXT_INPUT;

    if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        context->ProcessMouseLeave();
        impl_->pointerInside = false;
        impl_->pointerCaptured = false;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            SDL_CaptureMouse(false);
        }
        return false;
    }
    if (!isMouse && !isKey) {
        return false;
    }
    if (isMouse && !target.inputEnabled) {
        context->ProcessMouseLeave();
        impl_->pointerInside = false;
        impl_->pointerCaptured = false;
        SDL_CaptureMouse(false);
        return false;
    }
    if (isKey && !target.keyboardEnabled) {
        return false;
    }

    if (isMouse) {
        float sourceX = 0, sourceY = 0;
        if (isMotion) {
            sourceX = event.motion.x;
            sourceY = event.motion.y;
        } else if (isButtonDown || isButtonUp) {
            sourceX = event.button.x;
            sourceY = event.button.y;
        } else {
            sourceX = event.wheel.mouse_x;
            sourceY = event.wheel.mouse_y;
        }
        const float localX = sourceX - target.viewX;
        const float localY = sourceY - target.viewY;
        const bool inView = localX >= 0 && localY >= 0 && localX < target.viewWidth &&
                            localY < target.viewHeight;
        const bool activeBefore = impl_->pointerCaptured;
        const float framebufferX = localX * float(target.width) / target.viewWidth;
        const float framebufferY = localY * float(target.height) / target.viewHeight;

        if (!inView && !activeBefore) {
            if (impl_->pointerInside) {
                context->ProcessMouseLeave();
                impl_->pointerInside = false;
            }
            return false;
        }

        context->ProcessMouseMove(static_cast<int>(std::lround(framebufferX)),
                                  static_cast<int>(std::lround(framebufferY)),
                                  RmlSDL::GetKeyModifierState());
        impl_->pointerInside = inView || activeBefore;
        const bool consumedBeforeRelease = activeBefore || context->IsMouseInteracting();

        if (isButtonDown && event.button.button == SDL_BUTTON_LEFT) {
            impl_->pointerCaptured = inView && context->IsMouseInteracting();
        }
        if (isMotion) {
            return consumedBeforeRelease;
        }
        if (isWheel) {
            context->ProcessMouseWheel(Rml::Vector2f(-event.wheel.x, -event.wheel.y),
                                       RmlSDL::GetKeyModifierState());
            return consumedBeforeRelease;
        }

        RmlSDL::InputEventHandler(context, target.window, event);
        if (isButtonUp && event.button.button == SDL_BUTTON_LEFT) {
            impl_->pointerCaptured = false;
            impl_->pointerInside = inView;
        }
        return consumedBeforeRelease;
    }

    if (isKey) {
        const bool propagates = RmlSDL::InputEventHandler(context, target.window, event);
        return !propagates;
    }
    return false;
}

void CanvasRuntime::render(World& world,
                           const AssetManager& assets,
                           int width,
                           int height,
                           float layoutWidth,
                           float layoutHeight,
                           bool inputEnabled) {
    if (width <= 0 || height <= 0 || layoutWidth <= 0 || layoutHeight <= 0) {
        return;
    }
    if (!impl_) {
        impl_ = std::make_unique<Impl>();
    }
    if (!impl_->prepare(world, assets, width, height, layoutWidth, layoutHeight, nullptr)) {
        return;
    }

    if (!inputEnabled) {
        impl_->context->ProcessMouseLeave();
        impl_->pointerInside = false;
        impl_->pointerCaptured = false;
    }
    impl_->context->Update();

    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    RenderTargetScope target(static_cast<unsigned int>(framebuffer));
    globalRml->renderer.SetViewport(width, height);
    globalRml->renderer.BeginFrame();
    impl_->context->Render();
    globalRml->renderer.EndFrame();
}
