#pragma once
#include "assets/assets.hpp"
#include "materials/material.hpp"
#include "materials/material_io.hpp"
#include "project/json_io.hpp"
#include "terrain/terrain.hpp"
#include <iostream>
#include <map>
namespace Terrains {
inline bool asset(const std::string& p) {
    return materialPathValid(p) && std::filesystem::path(p).extension() == ".terrain";
}
inline Json foliageTypes(const PayloadVector<FoliagePrototype>& types) {
    Json j = Json::array();
    for (const auto& p : types) {
        j.push_back({{"asset", p.asset},
                     {"color", {p.color.x, p.color.y, p.color.z}},
                     {"width", p.width},
                     {"height", p.height},
                     {"minScale", p.minScale},
                     {"maxScale", p.maxScale},
                     {"distance", p.distance},
                     {"billboard", p.billboard}});
    }
    return j;
}
inline Json foliageInstances(const PayloadVector<FoliageInstance>& instances) {
    Json j = Json::array();
    for (auto i : instances) {
        j.push_back({i.x, i.z, i.scale, i.yaw, i.prototype});
    }
    return j;
}
inline void parseFoliage(const Json& j, Data& d, bool trees) {
    auto& types = trees ? d.treeTypes : d.grassTypes;
    auto& instances = trees ? d.trees : d.grass;
    auto t = j.value(trees ? "treeTypes" : "grassTypes", Json::array()),
         v = j.value(trees ? "trees" : "grass", Json::array());
    if (!t.is_array() || t.size() > 16 || !v.is_array() || v.size() > (trees ? 10000u : 100000u)) {
        throw std::runtime_error("Terrain foliage limit exceeded");
    }
    for (const auto& p : t) {
        FoliagePrototype f;
        f.billboard = !trees && p.value("billboard", false);
        f.asset = p.at("asset").get<std::string>();
        auto c = p.at("color").get<std::array<float, 3>>();
        f.color = {c[0], c[1], c[2]};
        f.width = p.at("width").get<float>();
        f.height = p.at("height").get<float>();
        f.minScale = p.at("minScale").get<float>();
        f.maxScale = p.at("maxScale").get<float>();
        f.distance = p.at("distance").get<float>();
        auto range = [](float n, float lo, float hi) {
            return std::isfinite(n) && n >= lo && n <= hi;
        };
        auto ext = std::filesystem::path(f.asset).extension();
        if (!materialPathValid(f.asset) ||
            (!f.asset.empty() && (trees ? (!sourceModelAsset(f.asset) && ext != ".mesh" &&
                                           ext != ".model" && ext != ".lemesh" && ext != ".prefab")
                                        : !materialTexturePath(f.asset))) ||
            !range(f.width, .01f, 100) || !range(f.height, .01f, 100) ||
            !range(f.minScale, .01f, 100) || !range(f.maxScale, f.minScale, 100) ||
            !range(f.distance, 1, 2000) || !range(f.color.x, 0, 1) || !range(f.color.y, 0, 1) ||
            !range(f.color.z, 0, 1)) {
            throw std::runtime_error("Invalid foliage prototype");
        }
        types.push_back(f);
    }
    for (const auto& p : v) {
        if (!p.is_array() || p.size() != 5 ||
            (!p.at(4).is_number_integer() || p.at(4).get<double>() < 0 ||
             p.at(4).get<double>() >= double(types.size()))) {
            throw std::runtime_error("Invalid foliage instance");
        }
        FoliageInstance f{p[0].get<float>(),
                          p[1].get<float>(),
                          p[2].get<float>(),
                          p[3].get<float>(),
                          p[4].get<int>()};
        if (!std::isfinite(f.x) || !std::isfinite(f.z) || !contains(d, f.x, f.z) ||
            !std::isfinite(f.scale) || f.scale < .01f || f.scale > 100 || !std::isfinite(f.yaw) ||
            std::abs(f.yaw) > 7 || f.prototype < 0 || f.prototype >= int(types.size())) {
            throw std::runtime_error("Invalid foliage instance value");
        }
        instances.push_back(f);
    }
}
inline Json document(const Data& d) {
    if (!validCornerOffsets(d, d.corners)) {
        throw std::runtime_error("Cannot save invalid terrain corner geometry");
    }
    Json layers = Json::array();
    Json corners = Json::array();
    for (const auto& corner : d.corners) {
        corners.push_back(Json::array({corner.x, corner.z}));
    }
    for (const auto& l : d.layers) {
        layers.push_back({{"texture", l.texture},
                          {"color", {l.color.x, l.color.y, l.color.z}},
                          {"tiling", l.tiling},
                          {"normalMap", l.normalMap},
                          {"material", l.material},
                          {"normalStrength", l.normalStrength}});
    }
    return {{"format", "LegacyEngineTerrain"},
            {"version", 3},
            {"resolution", d.resolution},
            {"size", d.size},
            {"corners", std::move(corners)},
            {"textureSize", d.textureSize},
            {"heights", d.heights},
            {"weights", d.weights},
            {"layers", layers},
            {"lightmap", d.lightmap},
            {"grassTypes", foliageTypes(d.grassTypes)},
            {"treeTypes", foliageTypes(d.treeTypes)},
            {"grass", foliageInstances(d.grass)},
            {"trees", foliageInstances(d.trees)}};
}
inline std::shared_ptr<Data> parse(const Json& j) {
    if (j.at("format") != "LegacyEngineTerrain" ||
        (j.at("version") != 1 && j.at("version") != 2 && j.at("version") != 3)) {
        throw std::runtime_error("Unsupported terrain asset");
    }
    auto d = makeData();
    d->lightmap = j.value("lightmap", std::string{});
    if (!materialTexturePath(d->lightmap)) {
        throw std::runtime_error("Invalid terrain lightmap");
    }
    d->resolution = j.at("resolution").get<int>();
    d->size = j.at("size").get<float>();
    if ((d->resolution != 65 && d->resolution != 129 && d->resolution != 257) ||
        !std::isfinite(d->size) || d->size < 1 || d->size > 10000) {
        throw std::runtime_error("Terrain requires 65/129/257 samples and size 1..10000m");
    }
    const int version = j.at("version").get<int>();
    if (version < 3) {
        // Migrate v1/v2 uniform edge offsets into the new four-corner schema.
        // Each legacy edge moved both of its endpoints by the same amount.
        if (j.contains("edges")) {
            const auto& edges = j.at("edges");
            if (!edges.is_array() || edges.size() != 4) {
                throw std::runtime_error("Invalid terrain edges");
            }
            const float cell = d->size / (d->resolution - 1);
            float legacy[4]{};
            for (int i = 0; i < 4; ++i) {
                legacy[i] = edges.at(i).get<float>();
                if (!std::isfinite(legacy[i]) || legacy[i] < -cell + .0005f ||
                    legacy[i] > 10000.f - d->size) {
                    throw std::runtime_error("Invalid terrain edge extent");
                }
            }
            d->corners[0] = {-legacy[3], -legacy[0]};
            d->corners[1] = {legacy[1], -legacy[0]};
            d->corners[2] = {legacy[1], legacy[2]};
            d->corners[3] = {-legacy[3], legacy[2]};
        }
    } else {
        const auto& corners = j.at("corners");
        if (!corners.is_array() || corners.size() != 4) {
            throw std::runtime_error("Invalid terrain corners");
        }
        for (int i = 0; i < 4; ++i) {
            if (!corners.at(i).is_array() || corners.at(i).size() != 2) {
                throw std::runtime_error("Invalid terrain corner offset");
            }
            d->corners[i] = {corners.at(i).at(0).get<float>(),
                             corners.at(i).at(1).get<float>()};
        }
    }
    d->textureSize = j.value("textureSize", d->size); // Preserve legacy terrain appearance.
    if (!std::isfinite(d->textureSize) || d->textureSize < 1 || d->textureSize > 10000) {
        throw std::runtime_error("Invalid terrain texture reference size");
    }
    const auto count = std::size_t(d->resolution) * d->resolution;
    if (j.at("heights").size() != count || j.at("weights").size() != count ||
        j.at("layers").size() != 4) {
        throw std::runtime_error("Invalid terrain sample counts");
    }
    d->heights = j.at("heights").get<PayloadVector<float>>();
    d->weights = j.at("weights").get<PayloadVector<std::array<float, 4>>>();
    for (float h : d->heights) {
        if (!std::isfinite(h) || std::abs(h) > 10000) {
            throw std::runtime_error("Terrain heights exceed +/-10000m");
        }
    }
    if (!validCornerOffsets(*d, d->corners)) {
        throw std::runtime_error("Terrain corner offsets fold or exceed the 10km footprint limit");
    }
    for (auto& w : d->weights) {
        float total = 0;
        for (float v : w) {
            if (!std::isfinite(v) || v < 0 || v > 1) {
                throw std::runtime_error("Invalid terrain paint weight");
            }
            total += v;
        }
        if (total < .001f) {
            w = {1, 0, 0, 0};
        } else {
            for (float& v : w) {
                v /= total;
            }
        }
    }
    for (int i = 0; i < 4; ++i) {
        const auto& l = j.at("layers")[i];
        auto& out = d->layers[i];
        out.texture = l.at("texture").get<std::string>();
        out.normalMap = l.value("normalMap", std::string{});
        out.material = l.value("material", std::string{});
        if (!out.material.empty() && !materialAsset(out.material)) {
            throw std::runtime_error("Invalid terrain material");
        }
        out.normalStrength = l.value("normalStrength", 1.f);
        if (!materialTexturePath(out.normalMap) || !std::isfinite(out.normalStrength) ||
            out.normalStrength < 0 || out.normalStrength > 4) {
            throw std::runtime_error("Invalid terrain normal map");
        }
        const auto& c = l.at("color");
        if (!c.is_array() || c.size() != 3) {
            throw std::runtime_error("Invalid terrain color");
        }
        out.color = {c[0].get<float>(), c[1].get<float>(), c[2].get<float>()};
        out.tiling = l.at("tiling").get<float>();
        if (!materialTexturePath(out.texture) || !std::isfinite(out.tiling) || out.tiling < .01f ||
            out.tiling > 1000 || !std::isfinite(out.color.x) || !std::isfinite(out.color.y) ||
            !std::isfinite(out.color.z) || out.color.x < 0 || out.color.y < 0 || out.color.z < 0 ||
            out.color.x > 1 || out.color.y > 1 || out.color.z > 1) {
            throw std::runtime_error("Invalid terrain layer");
        }
    }
    parseFoliage(j, *d, false);
    parseFoliage(j, *d, true);
    d->chunks.assign(chunkCount(*d) * chunkCount(*d), 0);
    d->heightChunks = d->chunks;
    d->bounds.assign(d->chunks.size(), {});
    return d;
}
inline void load(Terrain& t, const AssetManager& assets) {
    if (t.asset.empty()) {
        return;
    }
    const auto path = assets.resolve(t.asset).generic_string();
    if (t.loaded == "error:" + t.asset) {
        return;
    }
    if (t.loaded != path) {
        if (!asset(t.asset)) {
            throw std::runtime_error("Expected .terrain asset");
        }
        t.data = parse(readJsonFile(path, 32 * 1024 * 1024));
        t.loaded = path;
        t.savedRevision = t.data->revision;
    }
}
inline void save(Terrain& t, const AssetManager& assets) {
    if (!t.data) {
        throw std::runtime_error("Terrain data unavailable");
    }
    if (t.asset.empty()) {
        std::filesystem::create_directories(assets.resolve("Terrains"));
        for (unsigned n = 1;; ++n) {
            t.asset = "Terrains/Terrain-" + std::to_string(n) + ".terrain";
            if (!std::filesystem::exists(assets.resolve(t.asset))) {
                break;
            }
        }
    }
    if (!asset(t.asset)) {
        throw std::runtime_error("Expected .terrain asset");
    }
    parse(document(*t.data));
    writeJsonFile(assets.resolve(t.asset), document(*t.data));
    t.loaded = assets.resolve(t.asset).generic_string();
    t.savedRevision = t.data->revision;
}
inline void saveAll(World& world, const AssetManager& assets) {
    std::map<std::string, unsigned> written;
    world.each<Terrain>([&](Entity, Terrain& t) {
        load(t, assets);
        if (!t.data) {
            throw std::runtime_error("Terrain data unavailable");
        }
        auto signature = t.data->revision;
        auto existing = written.find(t.asset);
        if (!t.asset.empty() && existing != written.end() && existing->second != signature) {
            t.asset.clear();
            t.loaded.clear();
        }
        if (t.asset.empty() || t.savedRevision != t.data->revision) {
            save(t, assets);
        }
        written[t.asset] = signature;
    });
}
inline void update(World& world, const AssetManager& assets) {
    world.eachMutable<Terrain>([&](Entity, Terrain& t) {
        try {
            load(t, assets);
        } catch (const std::exception& e) {
            if (t.loaded != "error:" + t.asset) {
                std::cerr << "Terrain: " << e.what() << "\n";
                t.loaded = "error:" + t.asset;
            }
            t.data.reset();
        }
    });
}
} // namespace Terrains
