#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
namespace ProjectCreation {
inline std::string safeName(std::string name) {
    std::string result;
    for (unsigned char c : name) {
        if (c >= 32 && c != 127 && std::string("<>:\"/\\|?*").find(char(c)) == std::string::npos) {
            result += char(c);
        }
    }
    while (!result.empty() && (result.back() == '.' || result.back() == ' ')) {
        result.pop_back();
    }
    const auto start = result.find_first_not_of(' ');
    result = start == result.npos ? "" : result.substr(start);
    if (result.empty() || result == "." || result == "..") {
        result = "New Project";
    }
    auto base = result.substr(0, result.find('.'));
    for (char& c : base) {
        c = char(std::toupper(static_cast<unsigned char>(c)));
    }
    const bool device =
        base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" ||
        (base.size() == 4 && (base.substr(0, 3) == "COM" || base.substr(0, 3) == "LPT") &&
         base[3] >= '1' && base[3] <= '9');
    if (device) {
        result = "Project_" + result;
    }
    if (result.size() > 120) {
        std::size_t cut = 120;
        while (cut && (static_cast<unsigned char>(result[cut]) & 0xc0) == 0x80) {
            --cut;
        }
        result.resize(cut);
    }
    return result;
}
// Own only a directory created atomically by this operation. On failure remove
// that incomplete project, never an existing user directory or its contents.
template <class Save>
inline std::filesystem::path create(const std::filesystem::path& selected, Save save) {
    if (selected.empty() || selected.filename().empty()) {
        throw std::runtime_error("Choose a project name and parent directory");
    }
    const auto leaf =
        selected.extension() == ".legacy" ? selected.stem().string() : selected.filename().string();
    const auto name = safeName(leaf);
    const auto parent =
        selected.has_parent_path() ? selected.parent_path() : std::filesystem::current_path();
    if (!std::filesystem::is_directory(parent)) {
        throw std::runtime_error("Project parent directory does not exist");
    }
    const auto folder = parent / name;
    if (!std::filesystem::create_directory(folder)) {
        throw std::runtime_error("Project folder already exists: " + folder.string() +
                                 ". Open it or choose another name.");
    }
    try {
        std::filesystem::create_directory(folder / "Assets");
        std::filesystem::create_directory(folder / "Settings");
        const auto project = folder / (name + ".legacy");
        save(project);
        if (!std::filesystem::is_regular_file(project)) {
            throw std::runtime_error("Project save did not produce a project file");
        }
        return project;
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
        throw;
    }
}
} // namespace ProjectCreation
