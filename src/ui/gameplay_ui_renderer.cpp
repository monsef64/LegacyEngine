#include "ui/gameplay_ui_renderer.hpp"

#include "assets/assets.hpp"
#include "project/json_io.hpp"
#include "scripting/luau_vm.hpp"
#include "editor_font.hpp"
#include "RmlUi_Platform_SDL.h"
#include "RmlUi_Renderer_GL3.h"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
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
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
thread_local unsigned int currentRmlFramebuffer = 0;

constexpr std::size_t maxRmlFileBytes = 64u * 1024u * 1024u;
constexpr std::size_t maxRmlImagePixels = 16u * 1024u * 1024u;
constexpr const char* rmlIdPrefix = "legacy-ui-";

struct RmlFile {
    std::vector<unsigned char> bytes;
    std::size_t cursor = 0;
};

class GameplayRmlFileInterface final : public Rml::FileInterface {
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
        if (!gameplayUIImagePathValid(relative)) {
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

class GameplayRmlSystemInterface final : public SystemInterface_SDL {
  public:
    void JoinPath(Rml::String& translatedPath,
                  const Rml::String& documentPath,
                  const Rml::String& path) override {
        // The default RmlUi implementation strips one leading slash from every
        // absolute path. Preserve protocol-relative URLs so the asset-only file
        // interface can reject them instead of resolving //host/file inside Assets.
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

class GameplayRmlRenderInterface final : public RenderInterface_GL3 {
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
    GameplayRmlSystemInterface system;
    GameplayRmlFileInterface files;
    GameplayRmlRenderInterface renderer;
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

std::string elementId(Entity canvas, std::uint32_t element) {
    return std::string(rmlIdPrefix) + std::to_string(unsigned(canvas.index)) + "-" +
           std::to_string(unsigned(canvas.generation)) + "-" + std::to_string(element);
}
std::string controlId(Entity canvas, std::uint32_t element) {
    return elementId(canvas, element) + "-control";
}
std::string checkId(Entity canvas, std::uint32_t element) {
    return elementId(canvas, element) + "-check";
}
std::string valueId(Entity canvas, std::uint32_t element) {
    return elementId(canvas, element) + "-value";
}

bool readElementId(const Rml::Element* element, Entity& canvas, std::uint32_t& id) {
    if (!element) {
        return false;
    }
    const auto& text = element->GetId();
    if (text.rfind(rmlIdPrefix, 0) != 0) {
        return false;
    }
    unsigned index = 0, generation = 0, elementIdValue = 0;
    if (std::sscanf(text.c_str(), "legacy-ui-%u-%u-%u", &index, &generation, &elementIdValue) != 3 ||
        index >= UINT16_MAX || generation > UINT16_MAX) {
        return false;
    }
    canvas = Entity(index, generation);
    id = elementIdValue;
    return true;
}

GameplayUIElementRef elementRefFrom(Rml::Element* element) {
    while (element) {
        Entity canvas;
        std::uint32_t id = 0;
        if (readElementId(element, canvas, id)) {
            return {canvas, id};
        }
        element = element->GetParentNode();
    }
    return {};
}

GameplayUIElement* findElement(World& world, GameplayUIElementRef ref) {
    if (!ref.valid() || !world.alive(ref.canvas)) {
        return nullptr;
    }
    auto* canvas = world.tryGet<GameplayUI>(ref.canvas);
    if (!canvas) {
        return nullptr;
    }
    for (auto& element : canvas->elements) {
        if (element.id == ref.element) {
            return &element;
        }
    }
    return nullptr;
}
const GameplayUIElement* findElement(const World& world, GameplayUIElementRef ref) {
    if (!ref.valid() || !world.alive(ref.canvas)) {
        return nullptr;
    }
    const auto* canvas = world.tryGet<GameplayUI>(ref.canvas);
    if (!canvas) {
        return nullptr;
    }
    for (const auto& element : canvas->elements) {
        if (element.id == ref.element) {
            return &element;
        }
    }
    return nullptr;
}

void emitElementEvent(const GameplayUIElement& element,
                      const std::string& name,
                      bool hasValue = false,
                      bool booleanValue = false,
                      double numberValue = 0.0) {
    if (name.empty()) {
        return;
    }
    std::vector<LuauVM::EventValue> values;
    values.emplace_back(double(element.id));
    values.emplace_back(element.name);
    if (hasValue) {
        if (element.type == GameplayUIType::Checkbox) {
            values.emplace_back(booleanValue);
        } else {
            values.emplace_back(numberValue);
        }
    }
    LuauVM::postEvent(name, std::move(values));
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
    world.eachReadOnly<GameplayUI>([&](Entity entity, const GameplayUI& canvas) {
        hashValue(hash, entity.index);
        hashValue(hash, entity.generation);
        hashValue(hash, canvas.width);
        hashValue(hash, canvas.height);
        const auto count = canvas.elements.size();
        hashValue(hash, count);
        for (const auto& element : canvas.elements) {
            hashValue(hash, element.id);
            hashValue(hash, element.type);
            hashValue(hash, element.anchor);
            hashString(hash, element.name);
            hashString(hash, element.text);
            hashString(hash, element.imagePath);
            hashValue(hash, element.x);
            hashValue(hash, element.y);
            hashValue(hash, element.width);
            hashValue(hash, element.height);
            hashValue(hash, element.fontSize);
            hashValue(hash, element.color.r);
            hashValue(hash, element.color.g);
            hashValue(hash, element.color.b);
            hashValue(hash, element.color.a);
            hashValue(hash, element.textColor.r);
            hashValue(hash, element.textColor.g);
            hashValue(hash, element.textColor.b);
            hashValue(hash, element.textColor.a);
            hashValue(hash, element.visible);
            hashValue(hash, element.enabled);
            hashValue(hash, element.blocksInput);
            hashValue(hash, element.minimum);
            hashValue(hash, element.maximum);
            hashString(hash, element.clickEvent);
            hashString(hash, element.changeEvent);
            hashString(hash, element.enterEvent);
            hashString(hash, element.leaveEvent);
        }
    });
    return hash;
}

std::string formatNumber(float value) {
    if (!std::isfinite(value)) {
        value = 0;
    }
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(2) << value;
    return stream.str();
}
std::string cssNumber(float value) {
    if (!std::isfinite(value)) {
        value = 0;
    }
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(2) << value;
    return stream.str();
}
std::string preciseNumber(float value) {
    if (!std::isfinite(value)) {
        value = 0;
    }
    std::ostringstream stream;
    stream << std::setprecision(std::numeric_limits<float>::max_digits10) << value;
    return stream.str();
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

std::string cssStringEscape(const std::string& text) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text) {
        if (c == '"' || c == '\\' || c < 0x20) {
            result.push_back('\\');
            result.push_back(hex[(c >> 4) & 0xf]);
            result.push_back(hex[c & 0xf]);
            result.push_back(' ');
        } else {
            result.push_back(static_cast<char>(c));
        }
    }
    return result;
}
std::string cssColor(const GameplayUIColor& color) {
    auto channel = [](float value) {
        return int(std::lround(std::clamp(std::isfinite(value) ? value : 0.f, 0.f, 1.f) * 255.f));
    };
    const float alpha = std::clamp(std::isfinite(color.a) ? color.a : 0.f, 0.f, 1.f);
    std::ostringstream stream;
    stream << "rgba(" << channel(color.r) << ',' << channel(color.g) << ',' << channel(color.b)
           << ',' << std::fixed << std::setprecision(3) << alpha << ')';
    return stream.str();
}

std::string widgetStyle(const GameplayUI& canvas,
                        const GameplayUIElement& element,
                        float layoutWidth,
                        float layoutHeight,
                        int targetWidth,
                        int targetHeight) {
    const auto logical = GameplayUIRuntime::rect(canvas, element, layoutWidth, layoutHeight);
    const float scaleX = float(targetWidth) / std::max(layoutWidth, 1.f);
    const float scaleY = float(targetHeight) / std::max(layoutHeight, 1.f);
    const float x = logical.x * scaleX;
    const float y = logical.y * scaleY;
    const float width = logical.width * scaleX;
    const float height = logical.height * scaleY;
    const float fontScale = std::sqrt(std::max(.0001f,
        (layoutWidth / std::max(1, canvas.width)) *
        (layoutHeight / std::max(1, canvas.height)) * scaleX * scaleY));
    const float fontSize = std::clamp(element.fontSize * fontScale, 8.f, 128.f);
    const float rounding = std::clamp(height * .14f, 0.f, 12.f * fontScale);

    std::ostringstream style;
    style << "position:absolute;left:" << cssNumber(x) << "px;top:" << cssNumber(y)
          << "px;width:" << cssNumber(width) << "px;height:" << cssNumber(height)
          << "px;overflow:hidden;box-sizing:border-box;font-family:Roboto;font-size:"
          << cssNumber(fontSize) << "px;line-height:1.15;color:" << cssColor(element.textColor)
          << ";border-radius:" << cssNumber(rounding) << "px;";
    if (element.type == GameplayUIType::Text) {
        style << "display:flex;align-items:center;padding:0 " << cssNumber(8.f * scaleX)
              << "px;background-color:rgba(0,0,0,0);";
    } else {
        style << "background-color:" << cssColor(element.color) << ';';
    }
    if (element.type == GameplayUIType::Panel || element.type == GameplayUIType::Button ||
        element.type == GameplayUIType::Checkbox) {
        style << "border:1px solid rgba(255,255,255,0.34);";
    }
    if (element.type == GameplayUIType::Button) {
        style << "display:flex;align-items:center;justify-content:center;text-align:center;"
                 "padding:0 "
              << cssNumber(10.f * scaleX) << "px;";
    } else if (element.type == GameplayUIType::Checkbox) {
        style << "display:flex;align-items:center;text-align:left;padding:0 "
              << cssNumber(8.f * scaleX) << "px;";
    } else if (element.type == GameplayUIType::Slider) {
        style << "position:absolute;padding:0;";
    }
    if (!element.enabled) {
        style << "opacity:0.55;pointer-events:none;";
    } else if ((element.type == GameplayUIType::Panel || element.type == GameplayUIType::Text) &&
               !element.blocksInput) {
        style << "pointer-events:none;";
    } else {
        style << "pointer-events:auto;";
    }
    if (!element.imagePath.empty() && gameplayUIImagePathValid(element.imagePath)) {
        style << "background-image:url(\"" << cssStringEscape(element.imagePath)
              << "\");background-size:cover;background-position:center;";
    }
    return style.str();
}

std::string buildDocument(const World& world,
                          float layoutWidth,
                          float layoutHeight,
                          int targetWidth,
                          int targetHeight) {
    std::ostringstream rml;
    rml << "<rml><head><title>Gameplay UI</title><style>"
           "body{margin:0;padding:0;width:100%;height:100%;overflow:hidden;"
           "font-family:Roboto;background-color:rgba(0,0,0,0);pointer-events:none;}"
           "button{margin:0;color:#fff;text-align:center;cursor:pointer;}"
           "button:hover{border-color:rgba(255,255,255,0.9);}" 
           "button:active{border-color:#73cdff;}"
           "button:disabled{opacity:0.55;}"
           ".legacy-checkbox:hover{border-color:rgba(255,255,255,0.9);}"
           ".legacy-check{color:#fff;text-align:center;font-weight:bold;}"
           "input.legacy-slider{margin:0;padding:0;background-color:rgba(0,0,0,0);"
           "border:none;cursor:pointer;}"
           "input.legacy-slider slidertrack{height:5px;border-radius:3px;"
           "background-color:rgba(16,21,30,0.86);}" 
           "input.legacy-slider sliderprogress{height:5px;border-radius:3px;"
           "background-color:#73cdff;}"
           "input.legacy-slider sliderbar{width:14px;height:14px;border-radius:7px;"
           "background-color:#fff;}"
           "input.legacy-slider:disabled{opacity:0.55;}"
           "</style></head><body id=\"legacy-gameplay-ui\">";

    world.eachReadOnly<GameplayUI>([&](Entity canvasEntity, const GameplayUI& canvas) {
        for (const auto& element : canvas.elements) {
            if (!element.visible) {
                continue;
            }
            const auto id = elementId(canvasEntity, element.id);
            const auto style = htmlEscape(widgetStyle(
                canvas, element, layoutWidth, layoutHeight, targetWidth, targetHeight));
            const auto text = htmlEscape(element.text);
            const auto color = cssColor(element.textColor);
            const float scaleX = float(targetWidth) / std::max(layoutWidth, 1.f);
            const float scaleY = float(targetHeight) / std::max(layoutHeight, 1.f);
            const float logicalFontScale = std::sqrt(std::max(.0001f,
                (layoutWidth / std::max(1, canvas.width)) *
                (layoutHeight / std::max(1, canvas.height)) * scaleX * scaleY));
            const float fontSize = std::clamp(element.fontSize * logicalFontScale, 8.f, 128.f);

            if (element.type == GameplayUIType::Panel || element.type == GameplayUIType::Text) {
                rml << "<div id=\"" << id << "\" class=\""
                    << (element.type == GameplayUIType::Panel ? "legacy-panel" : "legacy-text")
                    << "\" style=\"" << style << "\">" << text << "</div>";
            } else if (element.type == GameplayUIType::Button) {
                rml << "<button id=\"" << id << "\" type=\"button\" class=\"legacy-button\""
                    << " style=\"" << style << "\"";
                if (!element.enabled) {
                    rml << " disabled=\"disabled\"";
                }
                rml << '>' << text << "</button>";
            } else if (element.type == GameplayUIType::Checkbox) {
                const auto logical = GameplayUIRuntime::rect(canvas, element, layoutWidth, layoutHeight);
                const float width = logical.width * scaleX;
                const float height = logical.height * scaleY;
                const float box = std::clamp(height * .52f,
                                             12.f * logicalFontScale,
                                             32.f * logicalFontScale);
                const float left = 8.f * scaleX;
                const float top = (height - box) * .5f;
                const float textLeft = left + box + 10.f * scaleX;
                rml << "<button id=\"" << id << "\" type=\"button\" class=\"legacy-checkbox\""
                    << " style=\"" << style << "\"";
                if (!element.enabled) {
                    rml << " disabled=\"disabled\"";
                }
                rml << "><span id=\"" << checkId(canvasEntity, element.id)
                    << "\" class=\"legacy-check\" style=\"position:absolute;left:"
                    << cssNumber(left) << "px;top:" << cssNumber(top) << "px;width:"
                    << cssNumber(box) << "px;height:" << cssNumber(box)
                    << "px;line-height:" << cssNumber(box) << "px;font-size:"
                    << cssNumber(box * .9f) << "px;display:"
                    << (element.checked ? "block" : "none") << ";\">&#10003;</span>"
                    << "<span style=\"position:absolute;left:" << cssNumber(textLeft)
                    << "px;right:" << cssNumber(6.f * scaleX)
                    << "px;top:0;height:100%;display:flex;align-items:center;color:"
                    << color << ";font-size:" << cssNumber(fontSize)
                    << "px;white-space:normal;\">" << text << "</span></button>";
            } else if (element.type == GameplayUIType::Slider) {
                const auto logical = GameplayUIRuntime::rect(canvas, element, layoutWidth, layoutHeight);
                const float width = logical.width * scaleX;
                const float height = logical.height * scaleY;
                const float inset = std::min(12.f * scaleX, width * .12f);
                const float sliderHeight = std::max(16.f, 18.f * logicalFontScale);
                const float sliderTop = std::max(0.f, height * .72f - sliderHeight * .5f);
                const float titleTop = 4.f * scaleY;
                rml << "<div id=\"" << id << "\" class=\"legacy-slider-root\" style=\""
                    << style << "pointer-events:none;\">"
                    << "<span style=\"position:absolute;left:" << cssNumber(8.f * scaleX)
                    << "px;right:" << cssNumber(60.f * scaleX) << "px;top:"
                    << cssNumber(titleTop) << "px;height:" << cssNumber(fontSize + 4.f)
                    << "px;overflow:hidden;color:" << color << ";font-size:"
                    << cssNumber(fontSize) << "px;pointer-events:none;\">" << text << "</span>"
                    << "<span id=\"" << valueId(canvasEntity, element.id)
                    << "\" style=\"position:absolute;right:" << cssNumber(8.f * scaleX)
                    << "px;top:" << cssNumber(titleTop) << "px;color:" << color
                    << ";font-size:" << cssNumber(fontSize * .75f) << "px;pointer-events:none;\">"
                    << formatNumber(element.value) << "</span>"
                    << "<input id=\"" << controlId(canvasEntity, element.id)
                    << "\" class=\"legacy-slider\" type=\"range\" min=\""
                    << preciseNumber(element.minimum) << "\" max=\"" << preciseNumber(element.maximum)
                    << "\" value=\"" << preciseNumber(element.value)
                    << "\" step=\"any\" style=\"position:absolute;left:"
                    << cssNumber(inset) << "px;right:" << cssNumber(inset) << "px;top:"
                    << cssNumber(sliderTop) << "px;width:" << cssNumber(std::max(0.f, width - 2.f * inset))
                    << "px;height:" << cssNumber(sliderHeight) << "px;pointer-events:auto;\"";
                if (!element.enabled) {
                    rml << " disabled=\"disabled\"";
                }
                rml << "/>"
                    << "</div>";
            }
        }
    });

    rml << "</body></rml>";
    return rml.str();
}

GameplayUIElementRef hitTest(World& world,
                             float x,
                             float y,
                             float targetWidth,
                             float targetHeight) {
    std::vector<std::pair<Entity, GameplayUI*>> canvases;
    world.each<GameplayUI>([&](Entity entity, GameplayUI& canvas) {
        canvases.emplace_back(entity, &canvas);
    });
    for (auto canvas = canvases.rbegin(); canvas != canvases.rend(); ++canvas) {
        for (auto element = canvas->second->elements.rbegin();
             element != canvas->second->elements.rend(); ++element) {
            if (element->visible && element->enabled && element->blocksInput &&
                GameplayUIRuntime::rect(*canvas->second, *element, targetWidth, targetHeight)
                    .contains(x, y)) {
                return {canvas->first, element->id};
            }
        }
    }
    return {};
}

GameplayUIElementRef interactiveHitTest(World& world,
                                        float x,
                                        float y,
                                        float targetWidth,
                                        float targetHeight) {
    std::vector<std::pair<Entity, GameplayUI*>> canvases;
    world.each<GameplayUI>([&](Entity entity, GameplayUI& canvas) {
        canvases.emplace_back(entity, &canvas);
    });
    for (auto canvas = canvases.rbegin(); canvas != canvases.rend(); ++canvas) {
        for (auto element = canvas->second->elements.rbegin();
             element != canvas->second->elements.rend(); ++element) {
            if (!element->visible || !element->enabled ||
                !GameplayUIRuntime::rect(*canvas->second, *element, targetWidth, targetHeight)
                     .contains(x, y)) {
                continue;
            }
            if (GameplayUIRuntime::interactive(*element)) {
                return {canvas->first, element->id};
            }
            if (element->blocksInput) {
                return {};
            }
        }
    }
    return {};
}

float sliderValueAt(const GameplayUI& canvas,
                    const GameplayUIElement& element,
                    float mouseX,
                    float targetWidth,
                    float targetHeight) {
    const auto bounds = GameplayUIRuntime::rect(canvas, element, targetWidth, targetHeight);
    const float left = bounds.x + std::min(12.f, bounds.width * .12f);
    const float right = bounds.x + bounds.width - std::min(12.f, bounds.width * .12f);
    const float t = right > left ? std::clamp((mouseX - left) / (right - left), 0.f, 1.f) : 0.f;
    return element.minimum + (element.maximum - element.minimum) * t;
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

struct GameplayUIRuntime::Impl {
    struct EventBridge final : Rml::EventListener {
        Impl* owner = nullptr;
        explicit EventBridge(Impl* impl) : owner(impl) {}
        void ProcessEvent(Rml::Event& event) override {
            if (owner) {
                owner->processRmlEvent(event);
            }
        }
    };

    GameplayUIRuntime* runtime = nullptr;
    GlobalRml* global = nullptr;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    std::vector<Rml::ElementDocument*> assetDocuments;
    std::string contextName;
    std::uint64_t signature = 0;
    std::uint64_t canvasAssetSignature = 0;
    std::filesystem::path watchedAssetRoot;
    std::chrono::steady_clock::time_point assetCheckAt{};
    int width = 0, height = 0;
    float layoutWidth = 0, layoutHeight = 0;
    World* world = nullptr;
    const AssetManager* assets = nullptr;
    SDL_Window* window = nullptr;
    bool emitEvents = false;
    bool suppressEvents = false;
    bool pointerInside = false;
    bool needsUpdate = true;
    EventBridge eventBridge{this};
    std::unordered_map<std::string, bool> checkboxState;
    std::unordered_map<std::string, float> sliderState;

    explicit Impl(GameplayUIRuntime* owner) : runtime(owner) {}

    ~Impl() {
        if (context && globalRml) {
            context->UnloadAllDocuments();
            context->Update();
            Rml::RemoveContext(contextName);
            context = nullptr;
            document = nullptr;
            assetDocuments.clear();
        }
        if (global) {
            releaseRml();
            global = nullptr;
        }
    }

    bool hasVisibleElements(World& targetWorld) const {
        bool result = false;
        targetWorld.eachReadOnly<Canvas>([&](Entity, const Canvas& canvas) {
            result = result ||
                     (canvas.enabled && !canvas.rml.empty() &&
                      canvasAssetPathValid(canvas.rml, ".rml"));
        });
        targetWorld.eachReadOnly<GameplayUI>([&](Entity, const GameplayUI& canvas) {
            result = result || std::any_of(canvas.elements.begin(), canvas.elements.end(),
                                           [](const auto& element) { return element.visible; });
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
            contextName = "LegacyGameplayUI_" + std::to_string(nextContextId++);
            context = Rml::CreateContext(contextName,
                                         Rml::Vector2i(std::max(1, targetWidth),
                                                       std::max(1, targetHeight)),
                                         &global->renderer);
            if (!context) {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "RmlUi could not create gameplay context");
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

    bool hasLegacyVisibleElements(World& targetWorld) const {
        bool result = false;
        targetWorld.eachReadOnly<GameplayUI>([&](Entity, const GameplayUI& canvas) {
            result = result || std::any_of(canvas.elements.begin(), canvas.elements.end(),
                                           [](const auto& element) { return element.visible; });
        });
        return result;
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
                    throw std::runtime_error("The RML document has no <rml> root for the assigned stylesheet");
                }
                auto* loaded = context->LoadDocumentFromMemory(markup, canvas.rml);
                if (!loaded) {
                    throw std::runtime_error("RmlUi could not parse the assigned document");
                }
                loaded->Show();
                assetDocuments.push_back(loaded);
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

    void unloadDocument() {
        checkboxState.clear();
        sliderState.clear();
        if (context && (document || !assetDocuments.empty())) {
            context->UnloadAllDocuments();
            document = nullptr;
            assetDocuments.clear();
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
        world = nullptr;
        assets = nullptr;
        emitEvents = false;
        unloadDocument();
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
                 SDL_Window* targetWindow,
                 bool sendEvents) {
        if (targetWidth <= 0 || targetHeight <= 0 || targetLayoutWidth <= 0 ||
            targetLayoutHeight <= 0 || !ensureContext(targetWidth, targetHeight)) {
            return false;
        }
        world = &targetWorld;
        assets = &targetAssets;
        window = targetWindow ? targetWindow : window;
        emitEvents = sendEvents;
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
        layoutWidth = targetLayoutWidth;
        layoutHeight = targetLayoutHeight;
        const float ratioX = float(width) / std::max(layoutWidth, 1.f);
        const float ratioY = float(height) / std::max(layoutHeight, 1.f);
        context->SetDensityIndependentPixelRatio(
            std::max(.1f, std::sqrt(std::max(.0001f, ratioX * ratioY))));

        if (!hasVisibleElements(targetWorld)) {
            unloadDocument();
            return false;
        }
        auto nextSignature = documentSignature(
            targetWorld, targetAssets.root, width, height, layoutWidth, layoutHeight);
        const auto filesSignature = checkCanvasAssetFiles(targetWorld, targetAssets);
        hashValue(nextSignature, filesSignature);
        if (signature != nextSignature) {
            unloadDocument();
            if (hasLegacyVisibleElements(targetWorld)) {
                const auto markup = buildDocument(
                    targetWorld, layoutWidth, layoutHeight, width, height);
                document = context->LoadDocumentFromMemory(markup, "GameplayUI.rml");
                if (!document) {
                    signature = 0;
                    SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                                 "RmlUi could not parse the generated gameplay UI document");
                    return false;
                }
                document->AddEventListener("click", &eventBridge);
                targetWorld.eachReadOnly<GameplayUI>([&](Entity entity, const GameplayUI& canvas) {
                    for (const auto& element : canvas.elements) {
                        if (!element.visible || element.type != GameplayUIType::Slider) {
                            continue;
                        }
                        if (auto* control = document->GetElementById(controlId(entity, element.id))) {
                            control->AddEventListener("change", &eventBridge);
                        }
                    }
                });
                document->Show();
            }
            loadCanvasDocuments(targetWorld, targetAssets);
            signature = nextSignature;
            needsUpdate = true;
        }
        syncDynamic(targetWorld);
        if (needsUpdate) {
            context->Update();
            needsUpdate = false;
        }
        return document != nullptr || !assetDocuments.empty();
    }

    void syncDynamic(World& targetWorld) {
        if (!document) {
            return;
        }
        suppressEvents = true;
        targetWorld.each<GameplayUI>([&](Entity entity, GameplayUI& canvas) {
            for (auto& element : canvas.elements) {
                if (!element.visible) {
                    continue;
                }
                const auto id = elementId(entity, element.id);
                if (element.type == GameplayUIType::Checkbox) {
                    auto* mark = document->GetElementById(checkId(entity, element.id));
                    if (!mark) {
                        continue;
                    }
                    auto found = checkboxState.find(id);
                    if (found == checkboxState.end() || found->second != element.checked) {
                        mark->SetProperty("display", element.checked ? "block" : "none");
                        checkboxState[id] = element.checked;
                        needsUpdate = true;
                    }
                } else if (element.type == GameplayUIType::Slider) {
                    auto* control = document->GetElementById(controlId(entity, element.id));
                    if (!control) {
                        continue;
                    }
                    auto found = sliderState.find(id);
                    if (found == sliderState.end() || found->second != element.value) {
                        control->SetAttribute("value", element.value);
                        if (auto* label = document->GetElementById(valueId(entity, element.id))) {
                            label->SetInnerRML(formatNumber(element.value));
                        }
                        sliderState[id] = element.value;
                        needsUpdate = true;
                    }
                }
            }
        });
        suppressEvents = false;
    }

    void setSliderValue(GameplayUIElementRef ref, GameplayUIElement& element, float value) {
        if (!std::isfinite(value)) {
            return;
        }
        value = std::clamp(value, element.minimum, element.maximum);
        element.value = value;
        const auto id = elementId(ref.canvas, ref.element);
        sliderState[id] = value;
        if (document) {
            if (auto* label = document->GetElementById(valueId(ref.canvas, ref.element))) {
                label->SetInnerRML(formatNumber(value));
            }
        }
    }

    void processRmlEvent(Rml::Event& event) {
        if (!world || suppressEvents || !emitEvents) {
            return;
        }
        auto ref = elementRefFrom(event.GetTargetElement());
        auto* element = findElement(*world, ref);
        if (!element || !element->visible || !element->enabled) {
            return;
        }

        if (event == "change" && element->type == GameplayUIType::Slider) {
            const float value = event.GetParameter<float>("value", element->value);
            const float clampedValue =
                std::clamp(std::isfinite(value) ? value : element->value,
                           element->minimum,
                           element->maximum);
            if (std::abs(clampedValue - element->value) > 0.000001f) {
                setSliderValue(ref, *element, clampedValue);
                emitElementEvent(*element, element->changeEvent, true, false, element->value);
            }
        } else if (event == "click") {
            bool hasValue = false;
            bool boolValue = element->checked;
            double numberValue = element->value;
            if (element->type == GameplayUIType::Checkbox) {
                element->checked = !element->checked;
                boolValue = element->checked;
                hasValue = true;
                checkboxState[elementId(ref.canvas, ref.element)] = element->checked;
                emitElementEvent(*element,
                                 element->changeEvent,
                                 true,
                                 element->checked,
                                 element->checked ? 1.0 : 0.0);
                if (document) {
                    if (auto* mark = document->GetElementById(checkId(ref.canvas, ref.element))) {
                        mark->SetProperty("display", element->checked ? "block" : "none");
                    }
                }
            } else if (element->type == GameplayUIType::Slider) {
                hasValue = true;
                if (auto* target = event.GetTargetElement()) {
                    const float value = target->GetAttribute<float>("value", element->value);
                    if (std::isfinite(value)) {
                        setSliderValue(ref, *element, value);
                    }
                }
                numberValue = element->value;
            }
            emitElementEvent(*element,
                             element->clickEvent,
                             hasValue,
                             boolValue,
                             numberValue);
        }
    }
};

GameplayUIRuntime::GameplayUIRuntime() = default;
GameplayUIRuntime::~GameplayUIRuntime() = default;
GameplayUIRuntime::GameplayUIRuntime(GameplayUIRuntime&&) noexcept = default;
GameplayUIRuntime& GameplayUIRuntime::operator=(GameplayUIRuntime&&) noexcept = default;

bool GameplayUIRuntime::interactive(const GameplayUIElement& element) {
    return element.type == GameplayUIType::Button || element.type == GameplayUIType::Checkbox ||
           element.type == GameplayUIType::Slider;
}

GameplayUIRect GameplayUIRuntime::rect(const GameplayUI& canvas,
                                       const GameplayUIElement& element,
                                       float targetWidth,
                                       float targetHeight,
                                       float originX,
                                       float originY,
                                       float scaleXOverride,
                                       float scaleYOverride) {
    const float baseWidth = std::max(1, canvas.width);
    const float baseHeight = std::max(1, canvas.height);
    const float scaleX = scaleXOverride > 0 ? scaleXOverride : targetWidth / baseWidth;
    const float scaleY = scaleYOverride > 0 ? scaleYOverride : targetHeight / baseHeight;
    float anchorX = 0, anchorY = 0;
    switch (element.anchor) {
    case GameplayUIAnchor::LeftTop:
        break;
    case GameplayUIAnchor::LeftMiddle:
        anchorY = .5f;
        break;
    case GameplayUIAnchor::LeftBottom:
        anchorY = 1.f;
        break;
    case GameplayUIAnchor::MiddleTop:
        anchorX = .5f;
        break;
    case GameplayUIAnchor::Center:
        anchorX = anchorY = .5f;
        break;
    case GameplayUIAnchor::MiddleBottom:
        anchorX = .5f;
        anchorY = 1.f;
        break;
    case GameplayUIAnchor::RightTop:
        anchorX = 1.f;
        break;
    case GameplayUIAnchor::RightMiddle:
        anchorX = 1.f;
        anchorY = .5f;
        break;
    case GameplayUIAnchor::RightBottom:
        anchorX = anchorY = 1.f;
        break;
    }
    const float width = std::max(0.f, element.width), height = std::max(0.f, element.height);
    return {originX + (anchorX * baseWidth + element.x - anchorX * width) * scaleX,
            originY + (anchorY * baseHeight + element.y - anchorY * height) * scaleY,
            width * scaleX,
            height * scaleY};
}

void GameplayUIRuntime::reset() {
    hovered_ = {};
    pressed_ = {};
    if (impl_) {
        impl_->clear();
    }
}

bool GameplayUIRuntime::capturesPointer(World& world,
                                       float x,
                                       float y,
                                       float layoutWidth,
                                       float layoutHeight,
                                       bool inputEnabled) const {
    if (!inputEnabled) {
        return false;
    }
    if (pressed_.valid() && world.alive(pressed_.canvas)) {
        const auto* element = findElement(world, pressed_);
        if (element && element->visible && element->enabled && element->blocksInput) {
            return true;
        }
    }
    if (impl_ && impl_->context && impl_->world == &world && impl_->context->IsMouseInteracting()) {
        return true;
    }
    return hitTest(world, x, y, layoutWidth, layoutHeight).valid();
}

void GameplayUIRuntime::processInput(World& world,
                                     float targetWidth,
                                     float targetHeight,
                                     float mouseX,
                                     float mouseY,
                                     bool inputEnabled,
                                     bool mouseDown,
                                     bool mousePressed,
                                     bool mouseReleased,
                                     bool sendEvents) {
    if (targetWidth <= 0 || targetHeight <= 0) {
        return;
    }
    if (!inputEnabled) {
        if (sendEvents && hovered_.valid()) {
            if (const auto* element = findElement(world, hovered_)) {
                emitElementEvent(*element, element->leaveEvent);
            }
        }
        hovered_ = {};
        pressed_ = {};
        return;
    }

    const auto nextHovered = interactiveHitTest(world, mouseX, mouseY, targetWidth, targetHeight);
    if (sendEvents && nextHovered != hovered_) {
        if (const auto* previous = findElement(world, hovered_)) {
            emitElementEvent(*previous, previous->leaveEvent);
        }
        if (const auto* next = findElement(world, nextHovered)) {
            emitElementEvent(*next, next->enterEvent);
        }
    }
    hovered_ = nextHovered;
    if (pressed_.valid() && (!world.alive(pressed_.canvas) || !findElement(world, pressed_))) {
        pressed_ = {};
    }
    if (mousePressed) {
        pressed_ = nextHovered;
    }
    if (pressed_.valid() && mouseDown) {
        if (auto* element = findElement(world, pressed_);
            element && element->type == GameplayUIType::Slider) {
            auto* canvas = world.tryGet<GameplayUI>(pressed_.canvas);
            if (canvas) {
                const float old = element->value;
                element->value = sliderValueAt(*canvas, *element, mouseX, targetWidth, targetHeight);
                if (sendEvents && std::abs(old - element->value) > .0001f) {
                    emitElementEvent(*element,
                                     element->changeEvent,
                                     true,
                                     false,
                                     element->value);
                }
            }
        }
    }
    if (mouseReleased) {
        if (pressed_.valid() && pressed_ == nextHovered) {
            if (auto* element = findElement(world, pressed_)) {
                if (element->type == GameplayUIType::Checkbox) {
                    element->checked = !element->checked;
                    if (sendEvents) {
                        emitElementEvent(*element,
                                         element->changeEvent,
                                         true,
                                         element->checked,
                                         element->checked ? 1.0 : 0.0);
                    }
                } else if (element->type == GameplayUIType::Slider) {
                    if (auto* canvas = world.tryGet<GameplayUI>(pressed_.canvas)) {
                        const float old = element->value;
                        element->value = sliderValueAt(*canvas,
                                                       *element,
                                                       mouseX,
                                                       targetWidth,
                                                       targetHeight);
                        if (sendEvents && std::abs(old - element->value) > .0001f) {
                            emitElementEvent(*element,
                                             element->changeEvent,
                                             true,
                                             false,
                                             element->value);
                        }
                    }
                }
                if (sendEvents) {
                    const bool hasValue = element->type == GameplayUIType::Checkbox ||
                                          element->type == GameplayUIType::Slider;
                    emitElementEvent(*element,
                                     element->clickEvent,
                                     hasValue,
                                     element->checked,
                                     element->value);
                }
            }
        }
        pressed_ = {};
    }
    if (!mouseDown && !mousePressed && pressed_.valid()) {
        pressed_ = {};
    }
}

void GameplayUIRuntime::updateHover(World& world,
                                    float x,
                                    float y,
                                    float layoutWidth,
                                    float layoutHeight,
                                    bool inputEnabled,
                                    bool sendEvents) {
    if (!inputEnabled || layoutWidth <= 0 || layoutHeight <= 0) {
        if (sendEvents && hovered_.valid()) {
            if (const auto* previous = findElement(world, hovered_)) {
                emitElementEvent(*previous, previous->leaveEvent);
            }
        }
        hovered_ = {};
        return;
    }
    const auto next = interactiveHitTest(world, x, y, layoutWidth, layoutHeight);
    if (sendEvents && next != hovered_) {
        if (const auto* previous = findElement(world, hovered_)) {
            emitElementEvent(*previous, previous->leaveEvent);
        }
        if (const auto* current = findElement(world, next)) {
            emitElementEvent(*current, current->enterEvent);
        }
    }
    hovered_ = next;
}

bool GameplayUIRuntime::processEvent(World& world,
                                     const AssetManager& assets,
                                     SDL_Event& event,
                                     const GameplayUIInputTarget& target) {
    if (!target.window || target.width <= 0 || target.height <= 0 || target.layoutWidth <= 0 ||
        target.layoutHeight <= 0 || target.viewWidth <= 0 || target.viewHeight <= 0) {
        return false;
    }
    if (const auto* eventWindow = SDL_GetWindowFromEvent(&event);
        eventWindow && eventWindow != target.window) {
        return false;
    }
    if (!impl_) {
        impl_ = std::make_unique<Impl>(this);
    }
    if (!impl_->prepare(world,
                        assets,
                        target.width,
                        target.height,
                        target.layoutWidth,
                        target.layoutHeight,
                        target.window,
                        target.emitEvents)) {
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
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            pressed_ = {};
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
        pressed_ = {};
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
        const bool activeBefore = pressed_.valid();
        const float layoutX = localX * target.layoutWidth / target.viewWidth;
        const float layoutY = localY * target.layoutHeight / target.viewHeight;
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

        const auto hit = inView ? interactiveHitTest(
                                      world, layoutX, layoutY, target.layoutWidth, target.layoutHeight)
                                : GameplayUIElementRef{};
        if (isButtonDown && event.button.button == SDL_BUTTON_LEFT) {
            pressed_ = hit;
        }
        const bool consumedBeforeRelease = capturesPointer(
            world, layoutX, layoutY, target.layoutWidth, target.layoutHeight, true);

        if (isMotion) {
            return consumedBeforeRelease;
        }
        if (isWheel) {
            context->ProcessMouseWheel(Rml::Vector2f(-event.wheel.x, -event.wheel.y),
                                       RmlSDL::GetKeyModifierState());
            return consumedBeforeRelease;
        }

        RmlSDL::InputEventHandler(context, target.window, event);
        const bool consumed = consumedBeforeRelease;
        if (isButtonUp && event.button.button == SDL_BUTTON_LEFT) {
            pressed_ = {};
            impl_->pointerInside = inView;
        }
        return consumed;
    }

    if (isKey) {
        const bool propagates = RmlSDL::InputEventHandler(context, target.window, event);
        return !propagates;
    }
    return false;
}

void GameplayUIRuntime::render(World& world,
                               const AssetManager& assets,
                               int width,
                               int height,
                               float layoutWidth,
                               float layoutHeight,
                               float mouseX,
                               float mouseY,
                               bool inputEnabled,
                               bool sendEvents) {
    if (width <= 0 || height <= 0 || layoutWidth <= 0 || layoutHeight <= 0) {
        return;
    }
    if (!impl_) {
        impl_ = std::make_unique<Impl>(this);
    }
    if (!impl_->prepare(world,
                        assets,
                        width,
                        height,
                        layoutWidth,
                        layoutHeight,
                        nullptr,
                        sendEvents)) {
        updateHover(world, mouseX, mouseY, layoutWidth, layoutHeight, inputEnabled, sendEvents);
        return;
    }

    if (!inputEnabled) {
        impl_->context->ProcessMouseLeave();
        impl_->pointerInside = false;
        pressed_ = {};
    }
    updateHover(world, mouseX, mouseY, layoutWidth, layoutHeight, inputEnabled, sendEvents);
    impl_->context->Update();
    impl_->needsUpdate = false;

    GLint framebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    RenderTargetScope target(static_cast<unsigned int>(framebuffer));
    globalRml->renderer.SetViewport(width, height);
    globalRml->renderer.BeginFrame();
    impl_->context->Render();
    globalRml->renderer.EndFrame();
}
