#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Persistent, screen-space UI authored in the editor and rendered by RmlUi at
// runtime. These value types are safe to serialize and snapshot with the ECS world.
enum class GameplayUIType : std::uint8_t { Panel, Text, Button, Checkbox, Slider };
enum class GameplayUIAnchor : std::uint8_t {
    LeftTop,
    LeftMiddle,
    LeftBottom,
    MiddleTop,
    Center,
    MiddleBottom,
    RightTop,
    RightMiddle,
    RightBottom
};

struct GameplayUIColor {
    float r = 0.18f, g = 0.36f, b = 0.68f, a = 1.0f;
};

struct GameplayUIElement {
    std::uint32_t id = 0;
    GameplayUIType type = GameplayUIType::Button;
    GameplayUIAnchor anchor = GameplayUIAnchor::LeftTop;
    std::string name = "Button";
    std::string text = "Button";
    // Optional project-relative image used as a CSS background by RmlUi.
    std::string imagePath;
    float x = 48.0f, y = 48.0f;
    float width = 180.0f, height = 48.0f;
    float fontSize = 20.0f;
    GameplayUIColor color{0.18f, 0.36f, 0.68f, 1.0f};
    GameplayUIColor textColor{1.0f, 1.0f, 1.0f, 1.0f};
    bool visible = true;
    bool enabled = true;
    bool blocksInput = true;
    bool checked = false;
    float value = 0.5f;
    float minimum = 0.0f;
    float maximum = 1.0f;
    // Event names are delivered through Luau's existing on/off/emit event bus.
    // Empty names disable that event for this element.
    std::string clickEvent = "ui.clicked";
    std::string changeEvent = "ui.changed";
    std::string enterEvent = "ui.entered";
    std::string leaveEvent = "ui.left";
};

inline constexpr std::size_t gameplayUIMaxElements = 512;

inline bool gameplayUIImagePathValid(const std::string& path) {
    if (path.empty()) {
        return true;
    }
    if (path.size() > 512 || path.find('\0') != std::string::npos ||
        path.front() == '/' || path.find('\\') != std::string::npos ||
        path.find(':') != std::string::npos) {
        return false;
    }
    std::size_t start = 0;
    while (start <= path.size()) {
        const auto end = path.find('/', start);
        const auto part = path.substr(start, end == std::string::npos ? end : end - start);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

inline bool canvasAssetPathValid(const std::string& path, const std::string& expectedExtension) {
    if (path.empty()) {
        return true;
    }
    if (!gameplayUIImagePathValid(path)) {
        return false;
    }
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }
    std::string extension = path.substr(dot);
    for (char& c : extension) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return extension == expectedExtension;
}

// Project asset references for a screen-space Canvas. The assigned RML is loaded
// by RmlUi at runtime; an optional RCSS asset is linked after the document's own
// head styles so its declarations can override them.
struct Canvas {
    bool enabled = true;
    std::string rml;
    std::string rcss;
};

// Legacy element-based UI retained for loading existing scenes. New UI is authored
// in .rml/.rcss assets assigned through Canvas.
struct GameplayUI {
    int width = 1280;
    int height = 720;
    // Editor preview is screen-space and intentionally hidden in 3D mode.
    // This preference never affects runtime rendering.
    bool editor2D = true;
    std::vector<GameplayUIElement> elements;
};
