#pragma once
#include "core/frustum.hpp"
#include <array>
#include <cstdint>
#include <glad/gl.h>
#include <vector>

namespace Cdlod {
struct Config {
    unsigned resolution = 0, gridCells = 16;
    float sizeX = 128, sizeZ = 128, minHeight = 0, maxHeight = 1;
    float distanceFactor = 3, morphStart = .7f;
};
struct Node {
    unsigned x = 0, z = 0, cells = 0, level = 0;
    float minHeight = 0, maxHeight = 0;
    std::array<unsigned, 4> children{{UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX}};
};
struct Instance {
    float x, z, scale, morphEnd;
};
struct Frame {
    // Both matrices operate in camera-relative world coordinates. Build the
    // view-projection without the large absolute camera translation upstream.
    Mat4 viewProjectionRelative, terrainRelative;
    Vec3 cameraLocal;
    Vec3 lightDirection{.4f, 1, .3f};
};
struct Counters {
    unsigned tested = 0, culled = 0, visibleNodes = 0, instances = 0, drawCalls = 0;
    double gpuMs = 0;
    bool gpuTimeAvailable = false;
};
class Tree {
    Config config_;
    std::vector<Node> nodes_;
    std::vector<float> distances_, distancesSquared_;
    std::vector<std::vector<Instance>> instances_;
    unsigned build(const std::uint16_t*, unsigned, unsigned, unsigned, unsigned);
    void selectNode(unsigned, const Frame&, const ViewFrustum&, Counters&);

  public:
    void load(const Config&, const std::uint16_t* heights);
    void select(const Frame&, Counters&);
    void select(const Frame&, const ViewFrustum&, Counters&);
    const Config& config() const {
        return config_;
    }
    const std::vector<Node>& nodes() const {
        return nodes_;
    }
    const std::vector<std::vector<Instance>>& instances() const {
        return instances_;
    }
};
class Renderer {
    struct Lod {
        GLuint vao = 0, vertices = 0, indices = 0, instances = 0;
        GLsizei count = 0;
        std::size_t capacity = 0;
    };
    Tree tree_;
    std::vector<Lod> lods_;
    GLuint program_ = 0, heightmap_ = 0, constants_ = 0;
    std::array<GLuint, 4> queries_{};
    std::array<bool, 4> pending_{};
    unsigned queryIndex_ = 0;
    bool timers_ = false;
    Counters counters_;

  public:
    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    // Explicit cleanup before destroying the GL context; load replaces resources.
    void shutdown();
    void load(const Config&, const std::uint16_t* heights);
    void draw(const Frame&);
    void timerQueries(bool enabled) {
        timers_ = enabled;
    }
    const Counters& counters() const {
        return counters_;
    }
};
} // namespace Cdlod
