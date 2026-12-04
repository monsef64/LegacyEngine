#include "project/project_creation.hpp"
#include <fstream>
#include <iostream>
int main() {
    const auto root = std::filesystem::path(".cache/project-creation-manual");
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto file = ProjectCreation::create(
        root / "Bad:Name?.legacy", [](const auto& path) { std::ofstream(path) << "{}"; });
    if (file != root / "BadName" / "BadName.legacy" ||
        !std::filesystem::is_directory(file.parent_path() / "Assets") ||
        !std::filesystem::is_directory(file.parent_path() / "Settings")) {
        return 1;
    }
    bool collision = false;
    try {
        ProjectCreation::create(root / "BadName.legacy", [](const auto&) {});
    } catch (const std::exception&) {
        collision = true;
    }
    if (!collision || !std::filesystem::exists(file)) {
        return 1;
    }
    bool rolledBack = false;
    try {
        ProjectCreation::create(root / "Failed.legacy", [](const auto&) {
            throw std::runtime_error("simulated save failure");
        });
    } catch (const std::exception&) {
        rolledBack = true;
    }
    if (!rolledBack || std::filesystem::exists(root / "Failed")) {
        return 1;
    }
    if (ProjectCreation::safeName("CON") == "CON" ||
        ProjectCreation::safeName(" . ") != "New Project") {
        return 1;
    }
    std::filesystem::remove_all(root);
    std::cout
        << "PROJECT_CREATION_OK sanitized named folder; reserved names; collision protection; rollback\n";
}
