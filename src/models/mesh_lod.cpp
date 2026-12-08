#include "models/mesh_lod.hpp"
#include "models/model_asset.hpp"
#include <meshoptimizer.h>
#include <numeric>

// Explicit asset-authoring operation; never run while importing or rendering.
// Original geometry, collision, skinning and lightmap topology remain untouched.
bool generateMeshLODs(const AssetManager& assets, const std::string& path) {
    auto document = modelDocument(assets, path);
    if (document.at("version") != 1 ||
        (document.contains("bones") && !document.at("bones").empty())) {
        throw std::runtime_error(
            "Generate LODs on an unskinned, single-mesh asset (not a model container)");
    }
    const auto mesh = loadModelAsset(assets, path);
    if (mesh.vertices.size() < 24) {
        return false;
    }
    MeshOwnedArray<unsigned> remap(mesh.vertices.size()), indices(mesh.vertices.size());
    const auto count = meshopt_generateVertexRemap(remap.data(),
                                                   nullptr,
                                                   mesh.vertices.size(),
                                                   mesh.vertices.data(),
                                                   mesh.vertices.size(),
                                                   sizeof(Vertex));
    MeshOwnedArray<Vertex> vertices(count);
    meshopt_remapVertexBuffer(
        vertices.data(), mesh.vertices.data(), mesh.vertices.size(), sizeof(Vertex), remap.data());
    meshopt_remapIndexBuffer(indices.data(), nullptr, mesh.vertices.size(), remap.data());
    Json levels = Json::array();
    std::size_t previous = indices.size();
    for (int level = 1; level <= 2; ++level) {
        MeshOwnedArray<unsigned> simplified(indices.size());
        const std::size_t target = std::max(
            std::size_t(3), (std::size_t(indices.size() * (level == 1 ? .5 : .2)) / 3) * 3);
        auto size = meshopt_simplify(simplified.data(),
                                     indices.data(),
                                     indices.size(),
                                     &vertices[0].position.x,
                                     vertices.size(),
                                     sizeof(Vertex),
                                     target,
                                     .02f,
                                     meshopt_SimplifyLockBorder);
        if (!size || size >= previous) {
            // A standalone mesh need not lock every perimeter vertex like a streamed chunk.
            // Keep original attribute indices: hard-normal and UV seams remain split.
            size = meshopt_simplify(simplified.data(),
                                    indices.data(),
                                    indices.size(),
                                    &vertices[0].position.x,
                                    vertices.size(),
                                    sizeof(Vertex),
                                    target,
                                    .05f,
                                    0);
        }
        if (!size || size >= previous) {
            continue;
        }
        previous = size;
        Json output = {{"format", "LegacyEngineMesh"},
                       {"version", 1},
                       {"importScale", 1},
                       {"vertexEncoding", "f32le-p3n3uv2"}};
        DocumentBytes packedVertices, packedIndices;
        packedVertices.reserve(vertices.size() * 32);
        packedIndices.reserve(size * 4);
        for (const auto& vertex : vertices) {
            ModelBuffers::appendVertex(packedVertices, vertex);
        }
        for (std::size_t i = 0; i < size; ++i) {
            ModelBuffers::append(packedIndices, simplified[i]);
        }
        output["vertices"] = Json::binary(std::move(packedVertices));
        output["indexEncoding"] = "u32le";
        output["indices"] = Json::binary(std::move(packedIndices));
        // Reserve unused names, never overwrite user-authored meshes.
        const auto base =
            std::filesystem::path(path).parent_path() /
            (std::filesystem::path(path).stem().string() + "_LOD" + std::to_string(level));
        auto destination = base.generic_string() + ".mesh";
        for (unsigned n = 2; std::filesystem::exists(assets.resolve(destination)); ++n) {
            destination = base.generic_string() + "_" + std::to_string(n) + ".mesh";
        }
        writeJsonFile(assets.resolve(destination), output);
        levels.push_back(
            {{"mesh", destination}, {"distance", level == 1 ? 20 : 50}, {"vertices", size}});
    }
    if (levels.empty()) {
        return false; // Irreducible meshes are a valid no-op; keep any existing LODs.
    }
    document["lods"] = levels;
    float scale = modelImportScale(document);
    if (document.contains("settings")) {
        scale *=
            modelImportScale(modelDocument(assets, document.at("settings").get<std::string>()));
    }
    document["lodSourceScale"] = scale;
    writeJsonFile(assets.resolve(path), document); // publish only once both levels are complete
    ++modelAssetRevision;
    return true;
}

DocumentArray<Json> generateChunkLODs(const Json& part) {
    DocumentArray<Json> levels;
    if (!part.value("rigidWeights", false) || !part.at("bones").empty()) {
        return levels;
    }
    const ModelBuffers::Vertices source(part);
    // A conversion-time working-set bound independent of the whole source model.
    if (source.size() < 24 || source.size() > 8192 * 3) {
        return levels;
    }
    MeshOwnedArray<Vertex> expanded;
    expanded.reserve(source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        const auto v = source.at(i);
        if (!validModelVertex(v)) {
            throw std::runtime_error("Invalid chunk LOD vertex");
        }
        expanded.push_back(v);
    }
    MeshOwnedArray<unsigned> remap(expanded.size()), indices(expanded.size());
    const auto count = meshopt_generateVertexRemap(
        remap.data(), nullptr, expanded.size(), expanded.data(), expanded.size(), sizeof(Vertex));
    MeshOwnedArray<Vertex> vertices(count);
    meshopt_remapVertexBuffer(
        vertices.data(), expanded.data(), expanded.size(), sizeof(Vertex), remap.data());
    meshopt_remapIndexBuffer(indices.data(), nullptr, expanded.size(), remap.data());
    decltype(expanded){}.swap(expanded);
    std::size_t previous = indices.size();
    for (int level = 1; level <= 2; ++level) {
        MeshOwnedArray<unsigned> simplified(indices.size());
        const auto target = std::max<std::size_t>(
            3, (std::size_t(indices.size() * (level == 1 ? .5 : .2)) / 3) * 3);
        const auto size = meshopt_simplify(simplified.data(),
                                           indices.data(),
                                           indices.size(),
                                           &vertices[0].position.x,
                                           vertices.size(),
                                           sizeof(Vertex),
                                           target,
                                           .02f,
                                           meshopt_SimplifyLockBorder);
        if (!size || size >= previous) {
            continue;
        }
        previous = size;
        Json output = Json::object();
        for (const auto* key : {"format",
                                "version",
                                "streamedPart",
                                "settings",
                                "importScale",
                                "node",
                                "rigidWeights",
                                "bones",
                                "weights"}) {
            if (part.contains(key)) {
                output[key] = part.at(key);
            }
        }
        DocumentBytes packedVertices, packedIndices;
        packedIndices.reserve(size * 4);
        packedVertices.reserve(std::min(size, vertices.size()) * 32);
        MeshOwnedArray<unsigned> compact(vertices.size(), UINT32_MAX);
        for (std::size_t i = 0; i < size; ++i) {
            const auto index = simplified[i];
            if (index >= vertices.size()) {
                throw std::runtime_error("Invalid simplified chunk index");
            }
            if (compact[index] == UINT32_MAX) {
                compact[index] = unsigned(packedVertices.size() / 32);
                ModelBuffers::appendVertex(packedVertices, vertices[index]);
            }
            ModelBuffers::append(packedIndices, compact[index]);
        }
        output["vertexEncoding"] = "f32le-p3n3uv2";
        output["indexEncoding"] = "u32le";
        output["vertices"] = Json::binary(std::move(packedVertices));
        output["indices"] = Json::binary(std::move(packedIndices));
        output["lodDistance"] = level == 1 ? 20 : 50;
        levels.push_back(std::move(output));
    }
    return levels;
}
