#pragma once
#include "editor/editor_palette.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace EditorThemes {
struct Custom {
    std::filesystem::path path;
    std::string label;
    ImGuiStyle style;
};
inline std::string trim(std::string s) {
    auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
inline std::vector<float> numbers(std::string value, bool color = false) {
    if (color) {
        if (value.size() < 8 || value.substr(0, 6) != "\"rgba(" ||
            value.substr(value.size() - 2) != ")\"") {
            throw std::runtime_error("Expected quoted rgba(r, g, b, a)");
        }
        value = value.substr(6, value.size() - 8);
    } else if (!value.empty() && value.front() == '[') {
        if (value.back() != ']') {
            throw std::runtime_error("Unclosed vector");
        }
        value = value.substr(1, value.size() - 2);
    }
    std::vector<float> out;
    std::stringstream in(value);
    std::string part;
    while (std::getline(in, part, ',')) {
        part = trim(part);
        size_t used = 0;
        float f = std::stof(part, &used);
        if (used != part.size() || !std::isfinite(f)) {
            throw std::runtime_error("Invalid finite number");
        }
        out.push_back(f);
    }
    return out;
}
// Deliberately bounded ImThemes TOML subset: root style keys plus [colors].
// Unknown keys/sections and duplicate assignments are errors, not silently ignored.
inline ImGuiStyle parse(const std::filesystem::path& path, std::string* themeName = nullptr) {
    std::string displayName = path.stem().string();
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > 256 * 1024 || ec) {
        throw std::runtime_error("Cannot read theme (limit 256 KiB)");
    }
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("Cannot open theme");
    }
    ImGuiStyle s;
    ImGui::StyleColorsDark(&s);
    std::string line;
    bool colors = false;
    unsigned n = 0;
    std::set<std::string> keys;
    try {
        while (std::getline(in, line)) {
            ++n;
            if (n == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0) {
                line.erase(0, 3);
            }
            bool quoted = false;
            size_t comment = line.size();
            for (size_t i = 0; i < line.size(); ++i) {
                if (quoted && line[i] == '\\' && i + 1 < line.size()) {
                    ++i;
                    continue;
                }
                if (line[i] == '"') {
                    quoted = !quoted;
                }
                if (line[i] == '#' && !quoted) {
                    comment = i;
                    break;
                }
            }
            line = trim(line.substr(0, comment));
            if (line.empty()) {
                continue;
            }
            if (line.front() == '[') {
                if (line != "[colors]" || colors) {
                    throw std::runtime_error("Only one [colors] section is supported");
                }
                colors = true;
                continue;
            }
            auto eq = line.find('=');
            if (eq == std::string::npos) {
                throw std::runtime_error("Expected key = value");
            }
            auto key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
            if (!keys.insert((colors ? "colors." : "") + key).second) {
                throw std::runtime_error("Duplicate key: " + key);
            }
            if (!colors && key == "themeName") {
                if (value.size() < 2 || value.front() != '"' || value.back() != '"') {
                    throw std::runtime_error("themeName must be a quoted string");
                }
                std::istringstream nameInput(value);
                if (!(nameInput >> std::quoted(displayName))) {
                    throw std::runtime_error("Invalid themeName");
                }
                nameInput >> std::ws;
                if (!nameInput.eof() || trim(displayName).empty() || displayName.size() > 160) {
                    throw std::runtime_error("themeName must contain 1..160 bytes of text");
                }
                for (unsigned char ch : displayName) {
                    if (ch < 32 || ch == 127) {
                        throw std::runtime_error("Control character in themeName");
                    }
                }
                continue;
            }
            if (colors) {
                if (key == "TabActive") {
                    key = "TabSelected";
                }
                if (key == "TabUnfocused") {
                    key = "TabDimmed";
                }
                if (key == "TabUnfocusedActive") {
                    key = "TabDimmedSelected";
                }
                if (key == "NavHighlight") {
                    key = "NavCursor";
                }
                int index = -1;
                for (int i = 0; i < ImGuiCol_COUNT; ++i) {
                    if (key == ImGui::GetStyleColorName(i)) {
                        index = i;
                    }
                }
                if (index < 0) {
                    throw std::runtime_error("Unknown color: " + key);
                }
                auto v = numbers(value, true);
                if (v.size() != 4 || v[0] < 0 || v[0] > 255 || v[1] < 0 || v[1] > 255 || v[2] < 0 ||
                    v[2] > 255 || v[3] < 0 || v[3] > 1) {
                    throw std::runtime_error("RGBA needs RGB 0..255 and alpha 0..1");
                }
                s.Colors[index] = ImVec4(v[0] / 255, v[1] / 255, v[2] / 255, v[3]);
                continue;
            }
            if (key == "tabMinWidthForCloseButton") {
                key = "tabCloseButtonMinWidthUnselected";
            }
            if (key == "alpha") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                if (v[0] > 1) {
                    throw std::runtime_error("Alpha must be 0..1");
                }
                s.Alpha = v[0];
                continue;
            }
            if (key == "disabledAlpha") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                if (v[0] > 1) {
                    throw std::runtime_error("Alpha must be 0..1");
                }
                s.DisabledAlpha = v[0];
                continue;
            }
            if (key == "windowPadding") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.WindowPadding = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "windowRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.WindowRounding = v[0];
                continue;
            }
            if (key == "windowBorderSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.WindowBorderSize = v[0];
                continue;
            }
            if (key == "windowMinSize") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.WindowMinSize = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "windowTitleAlign") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.WindowTitleAlign = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "windowMenuButtonPosition") {
                if (value == "\"Left\"") {
                    s.WindowMenuButtonPosition = ImGuiDir_Left;
                } else if (value == "\"Right\"") {
                    s.WindowMenuButtonPosition = ImGuiDir_Right;
                } else if (value == "\"None\"") {
                    s.WindowMenuButtonPosition = ImGuiDir_None;
                } else {
                    throw std::runtime_error("Expected Left, Right or None");
                }
                continue;
            }
            if (key == "childRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ChildRounding = v[0];
                continue;
            }
            if (key == "childBorderSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ChildBorderSize = v[0];
                continue;
            }
            if (key == "popupRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.PopupRounding = v[0];
                continue;
            }
            if (key == "popupBorderSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.PopupBorderSize = v[0];
                continue;
            }
            if (key == "framePadding") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.FramePadding = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "frameRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.FrameRounding = v[0];
                continue;
            }
            if (key == "frameBorderSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.FrameBorderSize = v[0];
                continue;
            }
            if (key == "itemSpacing") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ItemSpacing = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "itemInnerSpacing") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ItemInnerSpacing = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "cellPadding") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.CellPadding = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "indentSpacing") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.IndentSpacing = v[0];
                continue;
            }
            if (key == "columnsMinSpacing") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ColumnsMinSpacing = v[0];
                continue;
            }
            if (key == "scrollbarSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ScrollbarSize = v[0];
                continue;
            }
            if (key == "scrollbarRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ScrollbarRounding = v[0];
                continue;
            }
            if (key == "grabMinSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.GrabMinSize = v[0];
                continue;
            }
            if (key == "grabRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.GrabRounding = v[0];
                continue;
            }
            if (key == "tabRounding") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.TabRounding = v[0];
                continue;
            }
            if (key == "tabBorderSize") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.TabBorderSize = v[0];
                continue;
            }
            if (key == "tabCloseButtonMinWidthUnselected") {
                auto v = numbers(value);
                if (v.size() != 1) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.TabCloseButtonMinWidthUnselected = v[0];
                continue;
            }
            if (key == "colorButtonPosition") {
                if (value == "\"Left\"") {
                    s.ColorButtonPosition = ImGuiDir_Left;
                } else if (value == "\"Right\"") {
                    s.ColorButtonPosition = ImGuiDir_Right;
                } else if (value == "\"None\"") {
                    s.ColorButtonPosition = ImGuiDir_None;
                } else {
                    throw std::runtime_error("Expected Left, Right or None");
                }
                continue;
            }
            if (key == "buttonTextAlign") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.ButtonTextAlign = ImVec2(v[0], v[1]);
                continue;
            }
            if (key == "selectableTextAlign") {
                auto v = numbers(value);
                if (v.size() != 2) {
                    throw std::runtime_error("Wrong number of components");
                }
                for (float f : v) {
                    if (f < 0 || f > 4096) {
                        throw std::runtime_error("Style metric out of range");
                    }
                }
                s.SelectableTextAlign = ImVec2(v[0], v[1]);
                continue;
            }
            throw std::runtime_error("Unknown style key: " + key);
        }
    } catch (const std::exception& e) {
        throw std::runtime_error("Line " + std::to_string(n) + ": " + e.what());
    }
    if (s.WindowMinSize.x < 1 || s.WindowMinSize.y < 1) {
        throw std::runtime_error("windowMinSize components must be at least 1");
    }
    if (s.ColorButtonPosition == ImGuiDir_None) {
        throw std::runtime_error("colorButtonPosition must be Left or Right");
    }
    if (keys.empty()) {
        throw std::runtime_error("Theme is empty");
    }
    if (!keys.count("colors.TabSelectedOverline")) {
        s.Colors[ImGuiCol_TabSelectedOverline] = s.Colors[ImGuiCol_TabSelected];
    }
    if (!keys.count("colors.TabDimmedSelectedOverline")) {
        s.Colors[ImGuiCol_TabDimmedSelectedOverline] = s.Colors[ImGuiCol_TabDimmedSelected];
    }
    if (themeName) {
        *themeName = displayName;
    }
    return s;
}
inline std::vector<Custom> discover(const std::vector<std::filesystem::path>& folders,
                                    std::string& errors) {
    std::vector<Custom> result;
    std::set<std::filesystem::path> seen;
    errors.clear();
    for (const auto& folder : folders) {
        std::error_code ec;
        if (!std::filesystem::exists(folder, ec)) {
            continue;
        }
        std::filesystem::directory_iterator it(folder, ec), end;
        if (ec) {
            errors += folder.string() + ": " + ec.message() + "\n";
            continue;
        }
        for (; it != end; it.increment(ec)) {
            if (ec) {
                break;
            }
            auto path = std::filesystem::weakly_canonical(it->path(), ec);
            if (ec) {
                ec.clear();
                continue;
            }
            if (path.extension() != ".toml" || !it->is_regular_file(ec) ||
                !seen.insert(path).second) {
                continue;
            }
            try {
                std::string name;
                auto style = parse(path, &name);
                result.push_back({path, name, style});
            } catch (const std::exception& e) {
                errors += path.filename().string() + ": " + e.what() + "\n";
            }
        }
        if (ec) {
            errors += folder.string() + ": " + ec.message() + "\n";
        }
    }
    std::sort(result.begin(), result.end(), [](const Custom& a, const Custom& b) {
        return a.path < b.path;
    });
    return result;
}
} // namespace EditorThemes
