#include "models/tree_lod.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <meshoptimizer.h>
#include <sstream>
namespace {
float area(const MeshData& mesh) {
    double total = 0;
    for (std::size_t i = 0; i + 2 < mesh.vertices.size(); i += 3) {
        const auto n = cross(mesh.vertices[i + 1].position - mesh.vertices[i].position,
                             mesh.vertices[i + 2].position - mesh.vertices[i].position);
        total += std::sqrt(dot(n, n));
    }
    return float(total);
}
bool safeCache(const std::filesystem::path& folder) {
    if (folder.empty()) {
        return false;
    }
    auto prefix = folder.root_path();
    for (const auto& part : folder.relative_path()) {
        prefix /= part;
        if (std::filesystem::is_symlink(prefix)) {
            return false;
        }
    }
    return true;
}
} // namespace
TreeLodMeshes bakeTreeLODs(const MeshData& source, const std::filesystem::path& folder) {
    TreeLodMeshes levels;
    if (source.topology != MeshData::Topology::Triangles || source.vertices.size() < 72 ||
        source.vertices.size() > 300000 || source.vertices.size() % 3) {
        return levels;
    }
    std::uint64_t hash = 14695981039346656037ull;
    const auto* bytes = reinterpret_cast<const unsigned char*>(source.vertices.data());
    for (std::size_t i = 0; i < source.vertices.size() * sizeof(Vertex); ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    std::filesystem::path file;
    try {
        if (safeCache(folder)) {
            std::ostringstream name;
            name << std::hex << hash << "-v1-" << sizeof(Vertex) << ".lod";
            file = folder / name.str();
            if (!std::filesystem::is_symlink(file)) {
                std::ifstream in(file, std::ios::binary);
                std::uint64_t magic = 0;
                in.read(reinterpret_cast<char*>(&magic), sizeof(magic));
                if (in && magic == 0x31444f4c45455254ull) {
                    bool valid = true;
                    std::size_t previous = source.vertices.size();
                    for (auto& level : levels) {
                        std::uint32_t count = 0;
                        in.read(reinterpret_cast<char*>(&count), sizeof(count));
                        if (!in || count % 3 || count >= previous) {
                            valid = false;
                            break;
                        }
                        level.vertices.resize(count);
                        in.read(reinterpret_cast<char*>(level.vertices.data()),
                                std::streamsize(count * sizeof(Vertex)));
                        if (!in) {
                            valid = false;
                            break;
                        }
                        for (const auto& v : level.vertices) {
                            if (!std::isfinite(v.position.x) || !std::isfinite(v.position.y) ||
                                !std::isfinite(v.position.z) || !std::isfinite(v.normal.x) ||
                                !std::isfinite(v.normal.y) || !std::isfinite(v.normal.z) ||
                                !std::isfinite(v.u) || !std::isfinite(v.v)) {
                                valid = false;
                                break;
                            }
                        }
                        if (count) {
                            previous = count;
                        }
                    }
                    if (valid && in.peek() == std::char_traits<char>::eof()) {
                        return levels;
                    }
                }
            }
        }
    } catch (const std::filesystem::filesystem_error&) {
        file.clear();
    }
    levels = {};
    MeshOwnedArray<unsigned> remap(source.vertices.size()), indices(source.vertices.size());
    const auto count = meshopt_generateVertexRemap(remap.data(),
                                                   nullptr,
                                                   source.vertices.size(),
                                                   source.vertices.data(),
                                                   source.vertices.size(),
                                                   sizeof(Vertex));
    MeshOwnedArray<Vertex> vertices(count);
    meshopt_remapVertexBuffer(vertices.data(),
                              source.vertices.data(),
                              source.vertices.size(),
                              sizeof(Vertex),
                              remap.data());
    meshopt_remapIndexBuffer(indices.data(), nullptr, source.vertices.size(), remap.data());
    std::size_t previous = indices.size();
    const float originalArea = area(source);
    const float ratios[]{.65f, .35f, .15f}, errors[]{.005f, .015f, .035f};
    for (int level = 0; level < 3; ++level) {
        MeshOwnedArray<unsigned> result(indices.size());
        const auto target =
            std::max<std::size_t>(3, std::size_t(indices.size() * ratios[level]) / 3 * 3);
        const auto size = meshopt_simplify(result.data(),
                                           indices.data(),
                                           indices.size(),
                                           &vertices[0].position.x,
                                           vertices.size(),
                                           sizeof(Vertex),
                                           target,
                                           errors[level],
                                           meshopt_SimplifyLockBorder);
        if (!size || size >= previous) {
            continue;
        }
        MeshData candidate;
        candidate.vertices.reserve(size);
        for (std::size_t i = 0; i < size; ++i) {
            candidate.vertices.push_back(vertices[result[i]]);
        }
        // Keep alpha-card silhouettes/seams and reject major canopy loss. Trees
        // whose topology cannot simplify safely retain their original geometry.
        if (area(candidate) < originalArea * .8f) {
            continue;
        }
        previous = size;
        levels[level] = std::move(candidate);
    }
    if (!file.empty()) {
        try {
            std::filesystem::create_directories(folder);
            std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> cached;
            for (const auto& entry : std::filesystem::directory_iterator(folder)) {
                if (!entry.is_symlink() && entry.is_regular_file() &&
                    entry.path().extension() == ".lod") {
                    cached.emplace_back(entry.last_write_time(), entry.path());
                }
            }
            std::sort(cached.begin(), cached.end());
            for (std::size_t i = 0; i + 255 < cached.size(); ++i) {
                std::error_code ec;
                std::filesystem::remove(cached[i].second, ec);
            }
            auto temp = file;
            temp += ".tmp-" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
            std::ofstream out(temp, std::ios::binary);
            const std::uint64_t magic = 0x31444f4c45455254ull;
            out.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
            for (const auto& level : levels) {
                const auto n = std::uint32_t(level.vertices.size());
                out.write(reinterpret_cast<const char*>(&n), sizeof(n));
                out.write(reinterpret_cast<const char*>(level.vertices.data()),
                          std::streamsize(n * sizeof(Vertex)));
            }
            out.close();
            std::error_code ec;
            if (out) {
                std::filesystem::rename(temp, file, ec);
            }
            std::filesystem::remove(temp, ec);
        } catch (const std::filesystem::filesystem_error&) {
        }
    }
    return levels;
}
