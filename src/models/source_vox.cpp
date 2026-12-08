#include "models/source_scene.hpp"
#include <cstdlib>
#include <cstring>
#include <map>
// Check actual emitted geometry instead of imposing a voxel/RAM admission budget.
#define VOX_CHECK_MESH_GROWTH(vertices, indices)                                                   \
    do {                                                                                           \
        if (std::size_t(vertices) > maxModelVertices - 4 ||                                        \
            std::size_t(indices) > maxModelVertices - 6)                                           \
            throw std::runtime_error("VOX mesh triangle limit exceeded");                          \
    } while (false)
namespace {
void* voxMalloc(std::size_t n) {
    auto* p = std::malloc(n ? n : 1);
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}
void* voxCalloc(std::size_t n, std::size_t size) {
    auto* p = std::calloc(n ? n : 1, size ? size : 1);
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}
void* voxRealloc(void* old, std::size_t n) {
    auto* p = std::realloc(old, n ? n : 1);
    if (!p) {
        throw std::bad_alloc();
    }
    return p;
}
} // namespace
#define VOX_MALLOC voxMalloc
#define VOX_CALLOC voxCalloc
#define VOX_REALLOC voxRealloc
#define VOX_FREE std::free
#define VOX_LOADER_IMPLEMENTATION
#include "vox_loader.h"
namespace SourceModels {
Scene loadVox(const std::filesystem::path& source) {
    auto bytes = readFile(source);
    auto word = [&](std::size_t i) {
        if (i > bytes.size() || bytes.size() - i < 4) {
            throw std::runtime_error("Truncated VOX chunk");
        }
        return std::uint32_t(bytes[i]) | (std::uint32_t(bytes[i + 1]) << 8) |
               (std::uint32_t(bytes[i + 2]) << 16) | (std::uint32_t(bytes[i + 3]) << 24);
    };
    if (bytes.size() < 20 || std::memcmp(bytes.data(), "VOX ", 4) ||
        (word(4) != 150 && word(4) != 200) || std::memcmp(bytes.data() + 8, "MAIN", 4) ||
        word(12) != 0 || word(16) != bytes.size() - 20) {
        throw std::runtime_error("Invalid VOX header");
    }
    unsigned x = 0, y = 0, z = 0, models = 0, dimensions = 0;
    bool graph = false;
    for (std::size_t offset = 20; offset < bytes.size();) {
        if (bytes.size() - offset < 12) {
            throw std::runtime_error("Truncated VOX header");
        }
        auto length = word(offset + 4), children = word(offset + 8);
        auto at = offset + 12;
        if (length > bytes.size() - at || children > bytes.size() - at - length) {
            throw std::runtime_error("Truncated VOX payload");
        }
        if (children) {
            throw std::runtime_error("Unsupported nested VOX chunks");
        }
        auto named = [&](const char* name) {
            return std::memcmp(bytes.data() + offset, name, 4) == 0;
        };
        if (named("PACK")) {
            if (length != 4 || word(at) != 1) {
                throw std::runtime_error(
                    "VOX multi-model scenes must be exported as individual models");
            }
        }
        if (named("SIZE")) {
            if (length != 12 || ++dimensions > 1) {
                throw std::runtime_error("Expected one VOX size chunk");
            }
            x = word(at);
            y = word(at + 4);
            z = word(at + 8);
            if (!x || !y || !z || x > 256 || y > 256 || z > 256) {
                throw std::runtime_error("VOX dimensions must be 1..256");
            }
        }
        if (named("XYZI")) {
            if (length < 4 || ++models > 1 || !x || word(at) > (length - 4) / 4 ||
                length != 4ull + word(at) * 4ull) {
                throw std::runtime_error("Invalid VOX voxel chunk");
            }
            for (std::size_t i = at + 4; i < at + length; i += 4) {
                if (bytes[i] >= x || bytes[i + 1] >= y || bytes[i + 2] >= z || bytes[i + 3] == 0) {
                    throw std::runtime_error("Invalid VOX cell");
                }
            }
        }
        if (named("RGBA") && length != 1024) {
            throw std::runtime_error("Invalid VOX palette");
        }
        if (named("nTRN") || named("nGRP") || named("nSHP")) {
            graph = true;
        }
        offset = at + length;
    }
    if (models != 1) {
        throw std::runtime_error("VOX contains no voxel model");
    }
    struct Data {
        VoxArray3D value{};
        ~Data() {
            Vox_FreeArrays(&value);
        }
    } data;
    static const std::uint32_t palette[256] = {
#include "models/vox_palette.inc"
    };
    for (unsigned i = 0; i < 256; ++i) {
        auto c = palette[i];
        data.value.palette[i] = {static_cast<unsigned char>(c),
                                 static_cast<unsigned char>(c >> 8),
                                 static_cast<unsigned char>(c >> 16),
                                 static_cast<unsigned char>(c >> 24)};
    }
    if (Vox_LoadFromMemory(bytes.data(), unsigned(bytes.size()), &data.value) != VOX_SUCCESS) {
        throw std::runtime_error("vox_loader could not decode model");
    }
    auto& d = data.value;
    Scene scene;
    scene.nodes.push_back(node(source.stem().string()));
    if (graph) {
        scene.warnings +=
            "VOX: imported the single voxel model in local space; scene graph transforms/animation are not applied.\n";
    }
    std::map<std::uint32_t, Mesh> groups;
    if (d.indices.used < 0 || std::size_t(d.indices.used) > maxModelVertices ||
        d.indices.used % 3) {
        throw std::runtime_error("VOX mesh triangle limit exceeded");
    }
    for (int i = 0; i < d.indices.used; i += 3) {
        auto first = d.indices.array[i];
        if (first >= unsigned(d.colors.used)) {
            throw std::runtime_error("Invalid VOX color index");
        }
        auto c = d.colors.array[first];
        std::uint32_t color = std::uint32_t(c.r) | (std::uint32_t(c.g) << 8) |
                              (std::uint32_t(c.b) << 16) | (std::uint32_t(c.a) << 24);
        auto found = groups.find(color);
        if (found == groups.end()) {
            Material material;
            material.name = "Palette " + std::to_string(groups.size());
            material.values.color = {c.r / 255.f, c.g / 255.f, c.b / 255.f};
            material.values.alpha = c.a / 255.f;
            if (c.a < 255) {
                material.values.shader = 2;
            }
            Mesh mesh;
            mesh.material = unsigned(scene.materials.size());
            mesh.name = material.name;
            scene.materials.push_back(std::move(material));
            found = groups.emplace(color, std::move(mesh)).first;
        }
        auto& mesh = found->second;
        std::array<unsigned, 3> face{};
        for (int k = 0; k < 3; ++k) {
            auto id = d.indices.array[i + k];
            if (id >= unsigned(d.vertices.used) || id >= unsigned(d.normals.used)) {
                throw std::runtime_error("Invalid VOX vertex index");
            }
            auto p = d.vertices.array[id], n = d.normals.array[id];
            face[k] = unsigned(mesh.positions.size());
            mesh.positions.push_back({p.x, p.y, p.z});
            mesh.normals.push_back({n.x, n.y, n.z});
        }
        mesh.faces.push_back(face);
    }
    for (auto& pair : groups) {
        scene.meshes.push_back(std::move(pair.second));
    }
    return scene;
}
} // namespace SourceModels
