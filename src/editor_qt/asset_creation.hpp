#pragma once
#include "editor/object_forest.hpp"
#include "prefabs/prefab.hpp"
#include <QFile>
#include <limits>

namespace QtAssetCreation {
inline void validateLeaf(const std::filesystem::path& leaf) {
    const auto name = leaf.u8string();
    if (name.empty() || name == "." || name == ".." || name.back() == '.' || name.back() == ' ' ||
        name.find_first_of("/\\:*?\"<>|") != std::string::npos ||
        std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; })) {
        throw std::runtime_error(
            "Use a portable filename without separators, control characters or a trailing dot/space");
    }
    auto stem = leaf.stem().string();
    // Windows reserves device stems even when followed by an extension.
    stem = stem.substr(0, stem.find('.'));
    for (auto& character : stem) {
        character = char(std::toupper(static_cast<unsigned char>(character)));
    }
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
        (stem.size() == 4 && (stem.compare(0, 3, "COM") == 0 || stem.compare(0, 3, "LPT") == 0) &&
         stem[3] >= '1' && stem[3] <= '9')) {
        throw std::runtime_error("Filename is reserved on Windows");
    }
}
inline void writeNew(const std::filesystem::path& file, const std::string& bytes) {
    validateLeaf(file.filename());
    if (bytes.size() > std::size_t(std::numeric_limits<qint64>::max())) {
        throw std::runtime_error("Asset exceeds file writer length range");
    }
    QFile output(QString::fromStdString(file.u8string()));
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        throw std::runtime_error(output.errorString().toStdString());
    }
    // Remove only this newly-created file if publication fails. Never replace
    // another existing asset, even if it appeared after the file chooser.
    if (output.write(bytes.data(), qint64(bytes.size())) != qint64(bytes.size()) ||
        !output.flush()) {
        const auto error = output.errorString().toStdString();
        output.close();
        output.remove();
        throw std::runtime_error("Cannot finish asset: " + error);
    }
    output.close();
}
inline std::string prefabDocument(World& source, Entity primary, const ProjectIO::Meshes& meshes) {
    if (!source.has<Transform>(primary)) {
        throw std::runtime_error("Select a primary object with Transform");
    }
    World isolated;
    ObjectForests::copy(source, {primary}, primary, isolated, false, false);
    bool terrain = false;
    isolated.each<Terrain>([&](Entity, const Terrain&) { terrain = true; });
    if (terrain) {
        throw std::runtime_error(
            "Terrain-containing prefab creation needs the later terrain sidecar save workflow");
    }
    Prefabs::root(isolated);
    auto scene = parseJson(ProjectIO::encode(isolated, "", OrbitCamera{}, meshes));
    return Json{{"format", "LegacyEnginePrefab"}, {"version", 1}, {"scene", std::move(scene)}}.dump(
        2);
}
} // namespace QtAssetCreation
