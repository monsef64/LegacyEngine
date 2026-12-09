#pragma once
#include "assets/assets.hpp"
#include "input/input.hpp"
#include "project/json_io.hpp"
#include <fstream>
#include <iomanip>

// UI-independent codec shared by the ImGui and Qt editors. Does not construct
// InputState (which would replace InputState::current) or touch input capture.
namespace InputBindings {
using Bindings = std::map<std::string, std::array<int, 3>>;
inline std::filesystem::path path(const AssetManager& assets) {
    return (assets.root.filename() == "Assets" ? assets.root.parent_path() : assets.root) /
           "Settings/InputSettings.json";
}
inline bool validName(const std::string& name) {
    return !name.empty() && name.size() <= 128 && name.find('\0') == std::string::npos;
}
inline Json encode(const Bindings& bindings) {
    if (bindings.size() > 256) {
        throw std::runtime_error("Maximum 256 input actions");
    }
    Json buttons = Json::object();
    for (const auto& [name, slots] : bindings) {
        if (!validName(name)) {
            throw std::runtime_error("Invalid input name");
        }
        for (int code : slots) {
            if (!InputState::validBinding(code)) {
                throw std::runtime_error("Invalid input binding");
            }
        }
        buttons[name] = slots;
    }
    Json data{{"version", 2}, {"buttons", buttons}};
    if (data.dump().size() + 1 > 64 * 1024) {
        throw std::runtime_error("Input settings exceed 64 KiB");
    }
    return data;
}
inline Bindings load(const AssetManager& assets) {
    Bindings result;
    if (std::filesystem::exists(path(assets))) {
        const auto data = readJsonFile(path(assets), 64 * 1024);
        const int version = data.at("version");
        if ((version != 1 && version != 2) || !data.at("buttons").is_object() ||
            data.at("buttons").size() > 256) {
            throw std::runtime_error("Invalid input settings");
        }
        for (auto it = data.at("buttons").begin(); it != data.at("buttons").end(); ++it) {
            if (!validName(it.key())) {
                throw std::runtime_error("Invalid input name");
            }
            const auto values = version == 1 ? Json::array({it.value(), 0, 0}) : it.value();
            if (!values.is_array() || values.size() != 3) {
                throw std::runtime_error("Expected three input binding slots");
            }
            std::array<int, 3> slots{};
            for (int slot = 0; slot < 3; ++slot) {
                if (!values[slot].is_number_integer()) {
                    throw std::runtime_error("Invalid input binding");
                }
                const auto code = values[slot].get<std::int64_t>();
                if (code < 0 || code > 4096 || !InputState::validBinding(int(code))) {
                    throw std::runtime_error("Invalid input binding");
                }
                slots[slot] = int(code);
            }
            result.emplace(it.key(), slots);
        }
        return result;
    }
    const auto legacy = assets.resolve(".legacy-input");
    if (!std::filesystem::exists(legacy)) {
        return result;
    }
    if (std::filesystem::file_size(legacy) > 64 * 1024) {
        throw std::runtime_error("Input settings exceed 64 KiB");
    }
    std::ifstream in(legacy);
    if (!in) {
        throw std::runtime_error("Cannot open input settings");
    }
    std::string label;
    int key = 0;
    while (in >> std::ws && in.peek() != std::char_traits<char>::eof()) {
        if (!(in >> std::quoted(label) >> key) || !validName(label) || key <= 0 ||
            key >= SDL_SCANCODE_COUNT || result.size() >= 256) {
            throw std::runtime_error("Invalid input settings");
        }
        result[label] = {key, 0, 0};
    }
    if (in.bad()) {
        throw std::runtime_error("Cannot read input settings");
    }
    return result;
}
inline void save(const AssetManager& assets, const Bindings& bindings) {
    writeJsonFile(path(assets), encode(bindings));
}
inline std::string label(int code) {
    if (code == 0) {
        return "Unassigned";
    }
    if (code > InputState::mouseCode && code < InputState::mouseCode + 9) {
        const char* names[]{"", "Left", "Middle", "Right", "X1", "X2"};
        const int button = code - InputState::mouseCode;
        return std::string("Mouse ") + (button <= 5 ? names[button] : std::to_string(button));
    }
    if (code >= InputState::gamepadCode && InputState::validBinding(code)) {
        const char* name = SDL_GetGamepadStringForButton(
            static_cast<SDL_GamepadButton>(code - InputState::gamepadCode));
        return std::string("Pad ") + (name ? name : "?");
    }
    const char* name = SDL_GetScancodeName(static_cast<SDL_Scancode>(code));
    return name && *name ? name : "Key code " + std::to_string(code);
}
} // namespace InputBindings
