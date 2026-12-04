// Display-free manual selector walkthrough; no automated target or GL context.
#include "terrain/cdlod.hpp"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t size) {
    ++allocations;
    if (auto* p = std::malloc(size ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
int main() {
    Cdlod::Config config;
    config.resolution = 129;
    config.sizeX = 128;
    config.sizeZ = 256;
    config.minHeight = -10;
    config.maxHeight = 90;
    std::vector<std::uint16_t> height(129 * 129);
    for (unsigned z = 0; z < 129; ++z) {
        for (unsigned x = 0; x < 129; ++x) {
            height[z * 129 + x] = std::uint16_t((x + z) * 200);
        }
    }
    Cdlod::Tree tree;
    tree.load(config, height.data());
    if (tree.nodes().size() != 85) {
        return 1;
    }
    for (const auto& node : tree.nodes()) {
        for (unsigned z = node.z; z <= node.z + node.cells; ++z) {
            for (unsigned x = node.x; x <= node.x + node.cells; ++x) {
                const auto value = config.minHeight + (config.maxHeight - config.minHeight) *
                                                          height[z * 129 + x] / 65535.f;
                if (value < node.minHeight - .0001f || value > node.maxHeight + .0001f) {
                    return 1;
                }
            }
        }
    }
    Cdlod::Frame frame;
    frame.terrainRelative = transformMatrix({}, Quat{}, {1, 1, 1});
    frame.viewProjectionRelative = transformMatrix({}, Quat{}, {.001f, .001f, .001f});
    frame.cameraLocal = {64, 20, 128};
    Cdlod::Counters stats;
    const auto before = allocations.load();
    unsigned nearCount = 0;
    for (unsigned i = 0; i < 100; ++i) {
        frame.cameraLocal.x = float(i);
        tree.select(frame, stats);
        if (i == 0) {
            nearCount = stats.instances;
        }
        float area = 0;
        for (const auto& level : tree.instances()) {
            for (const auto& patch : level) {
                area += patch.scale * patch.scale;
            }
        }
        if (std::abs(area - 1.f) > .00001f) {
            return 1;
        }
    }
    if (allocations.load() != before) {
        return 1;
    }
    frame.cameraLocal = {10000, 10000, 10000};
    tree.select(frame, stats);
    if (stats.instances != 1 || nearCount <= stats.instances) {
        return 1;
    }
    frame.terrainRelative = transformMatrix({100000, 0, 0}, Quat{}, {1, 1, 1});
    tree.select(frame, stats);
    if (stats.instances || stats.culled != 1) {
        return 1;
    }
    bool invalid = false;
    try {
        auto bad = config;
        bad.resolution = 128;
        tree.load(bad, height.data());
    } catch (const std::exception&) {
        invalid = true;
    }
    if (!invalid) {
        return 1;
    }
    std::cout
        << "CDLOD_SELECTOR_OK nodes=85; min/max bounds; disjoint area coverage; near/far LOD; subtree culling; zero allocations across 100 selections\n";
}
