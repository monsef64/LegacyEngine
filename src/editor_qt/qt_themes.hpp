#pragma once
#include <QColor>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// The legacy editor's theme catalogue for Qt: the community palettes of
// editor_palette.hpp (Dark and Light are the Qt styles already built in) and
// custom .toml themes in the legacy format: optional themeName and style
// metrics, then one [colors] section with ImGui colour names. Colours that
// have no Qt widget counterpart are accepted and ignored.
namespace QtThemes {
struct Colors {
    QColor window{"#1e1e1e"}, panel, popup, input, inputHover, title, menuBar, tab, tabActive,
        tabHovered, button, buttonHover, text{"#ffffff"}, textDisabled{"#999999"}, border, check,
        separator, scrollBg, scrollGrab, selection;
    int rounding = 0;
};
struct Custom {
    std::filesystem::path path;
    std::string label;
    Colors colors;
};
inline QColor rgba(int r, int g, int b, float a = 1.f) {
    return QColor::fromRgbF(r / 255.f, g / 255.f, b / 255.f, a);
}
// ImGui's dark palette: the starting point for custom themes, as in the legacy
// loader, and the look of Qt's "Dark" style.
inline Colors dark() {
    Colors c;
    c.window = rgba(20, 22, 26);
    c.panel = rgba(24, 26, 30);
    c.popup = rgba(20, 22, 26);
    c.input = rgba(29, 32, 39);
    c.inputHover = rgba(40, 43, 49);
    c.title = rgba(12, 14, 18);
    c.menuBar = rgba(25, 27, 31);
    c.tab = rgba(20, 22, 26);
    c.tabActive = rgba(46, 48, 50);
    c.tabHovered = rgba(40, 43, 49);
    c.button = rgba(30, 34, 38);
    c.buttonHover = rgba(46, 48, 50);
    c.border = rgba(40, 43, 49);
    c.check = rgba(85, 146, 222);
    c.separator = rgba(33, 38, 49);
    c.scrollBg = rgba(12, 14, 18);
    c.scrollGrab = rgba(30, 34, 38);
    c.selection = rgba(54, 92, 134);
    return c;
}
inline Colors light() {
    Colors c;
    c.window = rgba(244, 247, 250);
    c.panel = rgba(233, 238, 244);
    c.popup = rgba(255, 255, 255);
    c.input = rgba(255, 255, 255);
    c.inputHover = rgba(239, 246, 253);
    c.title = rgba(220, 230, 240);
    c.menuBar = rgba(234, 240, 247);
    c.tab = rgba(220, 229, 239);
    c.tabActive = rgba(255, 255, 255);
    c.tabHovered = rgba(235, 243, 251);
    c.button = rgba(230, 237, 245);
    c.buttonHover = rgba(211, 229, 246);
    c.text = rgba(35, 48, 63);
    c.textDisabled = rgba(111, 126, 142);
    c.border = rgba(171, 184, 198);
    c.check = rgba(36, 119, 196);
    c.separator = rgba(198, 208, 219);
    c.scrollBg = rgba(225, 231, 238);
    c.scrollGrab = rgba(166, 180, 194);
    c.selection = rgba(184, 217, 244);
    c.rounding = 4;
    return c;
}
// Purple Comfy (RegularLunar), Rounded Visual Studio (RedNicStone), Classic
// Steam (metasprite), Comfortable Dark Cyan (SouthCraftX) and Dark Red
// (for40255): the community palettes shipped in editor_palette.hpp.
inline const std::vector<std::pair<const char*, Colors>>& builtin() {
    static const std::vector<std::pair<const char*, Colors>> themes = [] {
        std::vector<std::pair<const char*, Colors>> result;
        Colors c = dark();
        c.window = rgba(25, 25, 25);
        c.panel = rgba(25, 25, 25);
        c.popup = rgba(25, 25, 25);
        c.input = rgba(40, 40, 40);
        c.inputHover = rgba(97, 108, 146, .55f);
        c.title = rgba(25, 25, 25);
        c.menuBar = rgba(25, 25, 25);
        c.tab = rgba(128, 77, 255, .55f);
        c.tabActive = rgba(128, 77, 255, .75f);
        c.tabHovered = rgba(128, 77, 255, .65f);
        c.button = rgba(128, 77, 255, .55f);
        c.buttonHover = rgba(128, 77, 255, .75f);
        c.border = rgba(128, 77, 255, .55f);
        c.check = rgba(128, 77, 255);
        c.separator = rgba(128, 77, 255, .55f);
        c.scrollBg = rgba(25, 25, 25);
        c.scrollGrab = rgba(80, 50, 160);
        c.selection = rgba(128, 77, 255, .55f);
        c.rounding = 5;
        result.push_back({"Purple Comfy", c});

        c = dark();
        c.window = rgba(37, 37, 38);
        c.panel = rgba(37, 37, 38);
        c.popup = rgba(37, 37, 38);
        c.input = rgba(51, 51, 55);
        c.inputHover = rgba(29, 151, 236);
        c.title = rgba(37, 37, 38);
        c.menuBar = rgba(51, 51, 55);
        c.tab = rgba(37, 37, 38);
        c.tabActive = rgba(0, 119, 200);
        c.tabHovered = rgba(29, 151, 236);
        c.button = rgba(51, 51, 55);
        c.buttonHover = rgba(29, 151, 236);
        c.textDisabled = rgba(151, 151, 151);
        c.border = rgba(78, 78, 78);
        c.check = rgba(0, 119, 200);
        c.separator = rgba(78, 78, 78);
        c.scrollBg = rgba(51, 51, 55);
        c.scrollGrab = rgba(82, 82, 85);
        c.selection = rgba(0, 119, 200);
        c.rounding = 3;
        result.push_back({"Rounded Visual Studio", c});

        c = dark();
        c.window = rgba(73, 86, 66);
        c.panel = rgba(73, 86, 66);
        c.popup = rgba(61, 68, 51);
        c.input = rgba(61, 68, 51);
        c.inputHover = rgba(68, 76, 58);
        c.title = rgba(61, 68, 51);
        c.menuBar = rgba(61, 68, 51);
        c.tab = rgba(89, 107, 79);
        c.tabActive = rgba(150, 137, 45);
        c.tabHovered = rgba(137, 145, 130, .78f);
        c.button = rgba(73, 86, 66, .4f);
        c.buttonHover = rgba(89, 107, 79);
        c.textDisabled = rgba(127, 127, 127);
        c.border = rgba(137, 145, 130, .5f);
        c.check = rgba(150, 137, 45);
        c.separator = rgba(35, 40, 28);
        c.scrollBg = rgba(89, 107, 79);
        c.scrollGrab = rgba(71, 81, 61);
        c.selection = rgba(150, 137, 45);
        c.rounding = 0;
        result.push_back({"Classic Steam", c});

        c = dark();
        c.window = rgba(20, 22, 26);
        c.panel = rgba(24, 26, 30);
        c.popup = rgba(20, 22, 26);
        c.input = rgba(29, 32, 39);
        c.inputHover = rgba(40, 43, 49);
        c.title = rgba(12, 14, 18);
        c.menuBar = rgba(25, 27, 31);
        c.tab = rgba(20, 22, 26);
        c.tabActive = rgba(46, 48, 50);
        c.tabHovered = rgba(30, 34, 38);
        c.button = rgba(30, 34, 38);
        c.buttonHover = rgba(46, 48, 50);
        c.textDisabled = rgba(70, 81, 115);
        c.border = rgba(40, 43, 49);
        c.check = rgba(8, 242, 215);
        c.separator = rgba(33, 38, 49);
        c.scrollBg = rgba(12, 14, 18);
        c.scrollGrab = rgba(30, 34, 38);
        c.selection = rgba(68, 74, 255);
        c.rounding = 10;
        result.push_back({"Comfortable Dark Cyan", c});

        c = dark();
        c.window = rgba(10, 10, 10);
        c.panel = rgba(14, 14, 14);
        c.popup = rgba(0, 0, 0);
        c.input = rgba(30, 30, 30);
        c.inputHover = rgba(255, 0, 0, .56f);
        c.title = rgba(10, 10, 10);
        c.menuBar = rgba(20, 20, 20);
        c.tab = rgba(255, 0, 0, .44f);
        c.tabActive = rgba(255, 0, 0);
        c.tabHovered = rgba(255, 0, 0, .7f);
        c.button = rgba(255, 0, 0, .5f);
        c.buttonHover = rgba(255, 0, 0, .75f);
        c.textDisabled = rgba(127, 127, 127);
        c.border = rgba(255, 0, 0);
        c.check = rgba(255, 0, 0);
        c.separator = rgba(90, 20, 20);
        c.scrollBg = rgba(120, 0, 0);
        c.scrollGrab = rgba(255, 0, 0, .5f);
        c.selection = rgba(255, 0, 0);
        c.rounding = 0;
        result.push_back({"Dark Red", c});
        return result;
    }();
    return themes;
}

// Colour names the legacy format accepts: the ones Qt uses, and the other
// ImGui colours, which are validated and then ignored.
inline bool knownColor(const std::string& key) {
    static const std::set<std::string> names{"Text",
                                             "TextDisabled",
                                             "WindowBg",
                                             "ChildBg",
                                             "PopupBg",
                                             "Border",
                                             "BorderShadow",
                                             "FrameBg",
                                             "FrameBgHovered",
                                             "FrameBgActive",
                                             "TitleBg",
                                             "TitleBgActive",
                                             "TitleBgCollapsed",
                                             "MenuBarBg",
                                             "ScrollbarBg",
                                             "ScrollbarGrab",
                                             "ScrollbarGrabHovered",
                                             "ScrollbarGrabActive",
                                             "CheckMark",
                                             "SliderGrab",
                                             "SliderGrabActive",
                                             "Button",
                                             "ButtonHovered",
                                             "ButtonActive",
                                             "Header",
                                             "HeaderHovered",
                                             "HeaderActive",
                                             "Separator",
                                             "SeparatorHovered",
                                             "SeparatorActive",
                                             "ResizeGrip",
                                             "ResizeGripHovered",
                                             "ResizeGripActive",
                                             "Tab",
                                             "TabHovered",
                                             "TabActive",
                                             "TabUnfocused",
                                             "TabUnfocusedActive",
                                             "TabDimmed",
                                             "TabDimmedSelected",
                                             "TabSelected",
                                             "TabSelectedOverline",
                                             "DockingPreview",
                                             "DockingEmptyBg",
                                             "PlotLines",
                                             "PlotLinesHovered",
                                             "PlotHistogram",
                                             "PlotHistogramHovered",
                                             "TextSelectedBg",
                                             "DragDropTarget",
                                             "NavHighlight",
                                             "NavWindowingHighlight",
                                             "NavWindowingDimBg",
                                             "ModalWindowDimBg",
                                             "TableHeaderBg",
                                             "TableBorderStrong",
                                             "TableBorderLight",
                                             "TableRowBg",
                                             "TableRowBgAlt",
                                             "TextLink"};
    return names.count(key) != 0;
}
// Style metrics of the legacy format. Only the rounding values reach Qt.
inline bool knownStyle(const std::string& key) {
    static const std::set<std::string> names{"alpha",
                                             "disabledAlpha",
                                             "windowPadding",
                                             "windowRounding",
                                             "windowBorderSize",
                                             "windowMinSize",
                                             "windowTitleAlign",
                                             "windowMenuButtonPosition",
                                             "childRounding",
                                             "childBorderSize",
                                             "popupRounding",
                                             "popupBorderSize",
                                             "framePadding",
                                             "frameRounding",
                                             "frameBorderSize",
                                             "itemSpacing",
                                             "itemInnerSpacing",
                                             "cellPadding",
                                             "indentSpacing",
                                             "columnsMinSpacing",
                                             "scrollbarSize",
                                             "scrollbarRounding",
                                             "grabMinSize",
                                             "grabRounding",
                                             "tabRounding",
                                             "tabBorderSize",
                                             "tabMinWidthForCloseButton",
                                             "tabCloseButtonMinWidthUnselected",
                                             "colorButtonPosition",
                                             "buttonTextAlign",
                                             "selectableTextAlign",
                                             "separatorTextBorderSize",
                                             "separatorTextAlign",
                                             "separatorTextOffset",
                                             "mouseCursorScale",
                                             "antiAliasedLines",
                                             "antiAliasedLinesUseTex",
                                             "antiAliasedFill",
                                             "curveTessellationTol",
                                             "circleTessellationMaxError"};
    return names.count(key) != 0;
}
inline std::string trim(std::string s) {
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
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
        if (part.empty()) {
            throw std::runtime_error("Empty component");
        }
        std::size_t used = 0;
        const float number = std::stof(part, &used);
        if (used != part.size() || !std::isfinite(number)) {
            throw std::runtime_error("Expected a number");
        }
        out.push_back(number);
    }
    return out;
}
// Loads one legacy .toml theme. Unknown colour or style keys are errors, as
// in the legacy loader, so a typo is reported instead of silently ignored.
inline Colors parse(const std::filesystem::path& path, std::string* themeName) {
    std::string displayName = path.stem().string();
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > 256 * 1024 || ec) {
        throw std::runtime_error("Cannot read theme (limit 256 KiB)");
    }
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("Cannot open theme");
    }
    Colors c = dark();
    std::string line;
    bool colors = false;
    unsigned n = 0;
    std::set<std::string> keys;
    auto color = [&](const std::string& key, const QColor& value) {
        if (key == "WindowBg") {
            c.window = value;
        } else if (key == "ChildBg" || key == "DockingEmptyBg") {
            if (value.alpha() > 0) {
                c.panel = value;
            }
        } else if (key == "PopupBg") {
            c.popup = value;
        } else if (key == "FrameBg") {
            c.input = value;
        } else if (key == "FrameBgHovered" || key == "FrameBgActive") {
            c.inputHover = value;
        } else if (key == "TitleBg" || key == "TitleBgActive" || key == "TitleBgCollapsed") {
            c.title = value;
        } else if (key == "MenuBarBg") {
            c.menuBar = value;
        } else if (key == "Tab" || key == "TabDimmed" || key == "TabUnfocused") {
            c.tab = value;
        } else if (key == "TabActive" || key == "TabSelected" || key == "TabDimmedSelected" ||
                   key == "TabUnfocusedActive") {
            c.tabActive = value;
        } else if (key == "TabHovered") {
            c.tabHovered = value;
        } else if (key == "Button") {
            c.button = value;
        } else if (key == "ButtonHovered" || key == "ButtonActive") {
            c.buttonHover = value;
        } else if (key == "Text") {
            c.text = value;
        } else if (key == "TextDisabled") {
            c.textDisabled = value;
        } else if (key == "Border") {
            c.border = value;
        } else if (key == "CheckMark" || key == "SliderGrab" || key == "SliderGrabActive") {
            c.check = value;
        } else if (key == "Separator") {
            c.separator = value;
        } else if (key == "ScrollbarBg") {
            c.scrollBg = value;
        } else if (key == "ScrollbarGrab" || key == "ScrollbarGrabHovered" ||
                   key == "ScrollbarGrabActive") {
            c.scrollGrab = value;
        } else if (key == "TextSelectedBg" || key == "NavHighlight" || key == "Header" ||
                   key == "HeaderHovered" || key == "HeaderActive") {
            c.selection = value;
        }
    };
    while (std::getline(in, line)) {
        ++n;
        if (n == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0) {
            line.erase(0, 3);
        }
        bool quoted = false;
        std::size_t comment = line.size();
        for (std::size_t i = 0; i < line.size(); ++i) {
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
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            throw std::runtime_error("Expected key = value");
        }
        auto key = trim(line.substr(0, eq));
        const auto value = trim(line.substr(eq + 1));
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
            if (key == "TabUnfocused") {
                key = "TabDimmed";
            }
            if (key == "TabUnfocusedActive") {
                key = "TabDimmedSelected";
            }
            if (key == "NavHighlight") {
                key = "NavCursor";
            }
            if (key == "NavCursor") {
                key = "NavHighlight"; // One spelling in the accepted list.
            }
            if (!knownColor(key)) {
                throw std::runtime_error("Unknown color: " + key);
            }
            const auto v = numbers(value, true);
            if (v.size() != 4 || v[0] < 0 || v[0] > 255 || v[1] < 0 || v[1] > 255 || v[2] < 0 ||
                v[2] > 255 || v[3] < 0 || v[3] > 1) {
                throw std::runtime_error("RGBA needs RGB 0..255 and alpha 0..1");
            }
            color(key, rgba(int(v[0]), int(v[1]), int(v[2]), v[3]));
            continue;
        }
        if (key == "tabMinWidthForCloseButton") {
            key = "tabCloseButtonMinWidthUnselected";
        }
        if (!knownStyle(key)) {
            throw std::runtime_error("Unknown style key: " + key);
        }
        const auto v = numbers(value);
        if (v.empty() || v.size() > 4) {
            throw std::runtime_error("Wrong number of components");
        }
        for (float f : v) {
            if (f < 0 || f > 4096) {
                throw std::runtime_error("Style metric out of range");
            }
        }
        if ((key == "alpha" || key == "disabledAlpha") && (v.size() != 1 || v[0] > 1)) {
            throw std::runtime_error("Alpha must be 0..1");
        }
        if (key == "windowRounding" && v.size() == 1) {
            c.rounding = int(std::clamp(v[0], 0.f, 16.f));
        } else if (key == "frameRounding" && v.size() == 1 && c.rounding == 0) {
            c.rounding = int(std::clamp(v[0], 0.f, 8.f));
        }
    }
    if (themeName) {
        *themeName = displayName;
    }
    return c;
}
// Every .toml theme in the folders, sorted by path. Unreadable files are
// reported through `errors` and skipped.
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
                auto colors = parse(path, &name);
                result.push_back({path, name, colors});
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
// Semi-transparent theme colours sit on the window colour, so Qt never blends
// a button against an unknown backdrop.
inline QString hex(QColor value, QColor backdrop) {
    const float a = float(value.alphaF());
    value.setRed(int(value.red() * a + backdrop.red() * (1.f - a)));
    value.setGreen(int(value.green() * a + backdrop.green() * (1.f - a)));
    value.setBlue(int(value.blue() * a + backdrop.blue() * (1.f - a)));
    value.setAlpha(255);
    return value.name(QColor::HexRgb);
}
// A Qt style sheet for the widgets the editor uses.
inline QString styleSheet(const Colors& t) {
    const auto w = hex(t.window, t.window), panel = hex(t.panel, t.window),
               popup = hex(t.popup, t.window), input = hex(t.input, t.window),
               inputHover = hex(t.inputHover, t.input), title = hex(t.title, t.window),
               menuBar = hex(t.menuBar, t.window), tab = hex(t.tab, t.window),
               tabActive = hex(t.tabActive, t.window), tabHovered = hex(t.tabHovered, t.window),
               button = hex(t.button, t.window), buttonHover = hex(t.buttonHover, t.button),
               text = hex(t.text, t.window), textDisabled = hex(t.textDisabled, t.window),
               border = hex(t.border, t.window), check = hex(t.check, t.input),
               separator = hex(t.separator, t.window), scrollBg = hex(t.scrollBg, t.window),
               scrollGrab = hex(t.scrollGrab, scrollBg), selection = hex(t.selection, t.input);
    const auto radius = QString::number(std::clamp(t.rounding, 0, 24));
    QString sheet;
    sheet += QString("QWidget { background: %1; color: %2; }\n").arg(w, text);
    sheet += QString("QMainWindow, QDialog, QDockWidget, QScrollArea, QAbstractScrollArea "
                     "{ background: %1; color: %2; }\n")
                 .arg(w, text);
    sheet += QString("QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, "
                     "QAbstractSpinBox, QComboBox, QListView, QTreeView, QTableView, "
                     "QListWidget, QTreeWidget, QTableWidget { background: %1; color: %2; "
                     "selection-background-color: %3; selection-color: %2; border: 1px solid %4; "
                     "border-radius: %5px; padding: 2px; }\n")
                 .arg(input, text, selection, border, radius);
    sheet += QString("QLineEdit:hover, QPlainTextEdit:hover, QTextEdit:hover, QSpinBox:hover, "
                     "QDoubleSpinBox:hover, QComboBox:hover { background: %1; }\n")
                 .arg(inputHover);
    sheet += QString("QLineEdit:disabled, QPlainTextEdit:disabled, QTextEdit:disabled, "
                     "QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled, "
                     "QTreeView:disabled, QListView:disabled, QTableView:disabled { "
                     "background: %1; color: %2; }\n")
                 .arg(panel, textDisabled);
    sheet += QString("QComboBox QAbstractItemView { background: %1; color: %2; "
                     "selection-background-color: %3; selection-color: %2; }\n")
                 .arg(popup, text, selection);
    sheet += QString("QAbstractItemView::item:hover { background: %1; }\n"
                     "QAbstractItemView::item:selected { background: %2; color: %3; }\n")
                 .arg(buttonHover, selection, text);
    sheet += QString("QMenu { background: %1; color: %2; border: 1px solid %3; padding: 3px; }\n"
                     "QMenu::item { padding: 4px 22px 4px 22px; }\n"
                     "QMenu::item:selected { background: %4; color: %2; }\n"
                     "QMenu::separator { height: 1px; background: %5; margin: 4px 6px; }\n")
                 .arg(popup, text, border, buttonHover, separator);
    sheet += QString("QMenuBar { background: %1; color: %2; }\n"
                     "QMenuBar::item { background: transparent; padding: 4px 8px; }\n"
                     "QMenuBar::item:selected { background: %3; }\n")
                 .arg(menuBar, text, buttonHover);
    sheet += QString("QToolBar { background: %1; color: %2; border: 1px solid %3; "
                     "spacing: 3px; padding: 3px; }\n")
                 .arg(panel, text, border);
    sheet += QString("QToolButton, QPushButton { background: %1; color: %2; border: 1px solid %3; "
                     "border-radius: %4px; padding: 4px 8px; }\n"
                     "QToolButton:hover, QPushButton:hover { background: %5; }\n"
                     "QToolButton:pressed, QPushButton:pressed, QToolButton:checked, "
                     "QPushButton:checked { background: %6; }\n"
                     "QToolButton:disabled, QPushButton:disabled { color: %7; background: %8; }\n")
                 .arg(button, text, border, radius, buttonHover, selection, textDisabled, panel);
    sheet += QString("QDockWidget::title { background: %1; color: %2; padding: 5px 7px; "
                     "border-bottom: 1px solid %3; }\n")
                 .arg(title, text, border);
    sheet += QString("QTabWidget::pane { background: %1; border: 1px solid %2; top: -1px; }\n"
                     "QTabBar::tab { background: %3; color: %4; padding: 5px 10px; "
                     "border: 1px solid %2; border-top-left-radius: %5px; "
                     "border-top-right-radius: %5px; margin-right: 1px; }\n"
                     "QTabBar::tab:hover { background: %6; }\n"
                     "QTabBar::tab:selected { background: %7; border-bottom-color: %7; }\n")
                 .arg(panel, border, tab, text, radius, tabHovered, tabActive);
    sheet += QString("QHeaderView::section { background: %1; color: %2; border: 0px; "
                     "border-right: 1px solid %3; border-bottom: 1px solid %3; padding: 4px; }\n"
                     "QTableCornerButton::section { background: %1; border: 1px solid %3; }\n")
                 .arg(panel, text, separator);
    sheet += QString("QScrollBar:vertical { background: %1; width: 12px; margin: 0px; }\n"
                     "QScrollBar::handle:vertical { background: %2; min-height: 24px; "
                     "border-radius: 4px; }\nQScrollBar:horizontal { background: %1; "
                     "height: 12px; margin: 0px; }\nQScrollBar::handle:horizontal { "
                     "background: %2; min-width: 24px; border-radius: 4px; }\n"
                     "QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, "
                     "QScrollBar::sub-page { background: none; border: none; height: 0px; "
                     "width: 0px; }\n")
                 .arg(scrollBg, scrollGrab);
    sheet += QString("QStatusBar { background: %1; color: %2; border-top: 1px solid %3; }\n"
                     "QStatusBar::item { border: none; }\n")
                 .arg(title, text, border);
    sheet += QString("QToolTip { background: %1; color: %2; border: 1px solid %3; "
                     "padding: 3px; }\n")
                 .arg(popup, text, border);
    sheet += QString("QCheckBox, QRadioButton { color: %1; spacing: 6px; }\n"
                     "QCheckBox::indicator, QRadioButton::indicator { width: 14px; height: 14px; "
                     "border: 1px solid %2; background: %3; border-radius: %4px; }\n"
                     "QCheckBox::indicator:checked, QRadioButton::indicator:checked { "
                     "background: %5; border-color: %5; }\n")
                 .arg(text, border, input, QString::number(std::clamp(t.rounding, 0, 3)), check);
    sheet += QString("QGroupBox { color: %1; border: 1px solid %2; border-radius: %3px; "
                     "margin-top: 8px; padding-top: 6px; }\n"
                     "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }\n")
                 .arg(text, separator, radius);
    sheet += QString("QSplitter::handle { background: %1; }\nQProgressBar { background: %2; "
                     "color: %3; border: 1px solid %4; border-radius: %5px; text-align: center; }\n"
                     "QProgressBar::chunk { background: %6; }\n")
                 .arg(separator, input, text, border, radius, check);
    sheet += QString("QSlider::groove:horizontal { height: 4px; background: %1; }\n"
                     "QSlider::handle:horizontal { width: 12px; margin: -5px 0; "
                     "border-radius: 6px; background: %2; }\n"
                     "QSlider::groove:vertical { width: 4px; background: %1; }\n"
                     "QSlider::handle:vertical { height: 12px; margin: 0 -5px; "
                     "border-radius: 6px; background: %2; }\n")
                 .arg(separator, check);
    sheet += QString("QLabel:disabled { color: %1; }\n").arg(textDisabled);
    return sheet;
}
} // namespace QtThemes
