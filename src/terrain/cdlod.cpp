#include "terrain/cdlod.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Cdlod {
unsigned
Tree::build(const std::uint16_t* height, unsigned x, unsigned z, unsigned cells, unsigned level) {
    const unsigned id = unsigned(nodes_.size());
    nodes_.push_back({});
    nodes_[id].x = x;
    nodes_[id].z = z;
    nodes_[id].cells = cells;
    nodes_[id].level = level;
    float low = INFINITY, high = -INFINITY;
    if (level) {
        const auto half = cells / 2;
        for (unsigned i = 0; i < 4; ++i) {
            const auto child =
                build(height, x + (i & 1) * half, z + (i >> 1) * half, half, level - 1);
            nodes_[id].children[i] = child;
            low = std::min(low, nodes_[child].minHeight);
            high = std::max(high, nodes_[child].maxHeight);
        }
    } else {
        for (unsigned iz = z; iz <= z + cells; ++iz) {
            for (unsigned ix = x; ix <= x + cells; ++ix) {
                const float y = config_.minHeight +
                                (config_.maxHeight - config_.minHeight) *
                                    (height[std::size_t(iz) * config_.resolution + ix] / 65535.f);
                low = std::min(low, y);
                high = std::max(high, y);
            }
        }
    }
    nodes_[id].minHeight = low;
    nodes_[id].maxHeight = high;
    return id;
}
void Tree::load(const Config& cfg, const std::uint16_t* heights) {
    const unsigned cells = cfg.resolution ? cfg.resolution - 1 : 0;
    if (!heights || !cells || (cells & (cells - 1)) || cfg.resolution > 8193 || !cfg.gridCells ||
        (cfg.gridCells & (cfg.gridCells - 1)) || cfg.gridCells > 128 || cfg.gridCells > cells ||
        (cfg.gridCells < 2 && cells > 1) || !std::isfinite(cfg.sizeX) ||
        !std::isfinite(cfg.sizeZ) || cfg.sizeX <= 0 || cfg.sizeZ <= 0 ||
        !std::isfinite(cfg.minHeight) || !std::isfinite(cfg.maxHeight) ||
        cfg.maxHeight < cfg.minHeight || !std::isfinite(cfg.distanceFactor) ||
        cfg.distanceFactor < 2 || !std::isfinite(cfg.morphStart) || cfg.morphStart <= 0 ||
        cfg.morphStart >= 1) {
        throw std::runtime_error(
            "Invalid CDLOD heightmap/config (2^n+1, <=8193, grid power of two <=128)");
    }
    config_ = cfg;
    unsigned levels = 1;
    for (unsigned n = cells / cfg.gridCells; n > 1; n >>= 1) {
        ++levels;
    }
    const std::size_t leaves = std::size_t(cells / cfg.gridCells) * (cells / cfg.gridCells);
    if (leaves > (2 * 1024 * 1024 - 1) / 2) {
        throw std::runtime_error("CDLOD quadtree capacity too large");
    }
    nodes_.clear();
    nodes_.reserve((leaves * 4 - 1) / 3);
    build(heights, 0, 0, cells, levels - 1);
    distances_.resize(levels);
    distancesSquared_.resize(levels);
    instances_.clear();
    instances_.resize(levels);
    const float base = std::max(cfg.sizeX, cfg.sizeZ) * cfg.gridCells / cells * cfg.distanceFactor;
    for (unsigned level = 0; level < levels; ++level) {
        const float distance = std::ldexp(base, int(level));
        distances_[level] = distance;
        distancesSquared_[level] = distance * distance;
        const auto side = cells / (cfg.gridCells << level);
        instances_[level].reserve(std::size_t(side) * side);
    }
}
void Tree::selectNode(unsigned id,
                      const Frame& frame,
                      const ViewFrustum& frustum,
                      Counters& stats) {
    const auto& node = nodes_[id];
    ++stats.tested;
    const auto& c = config_;
    const float cellX = c.sizeX / (c.resolution - 1), cellZ = c.sizeZ / (c.resolution - 1);
    const Vec3 low{node.x * cellX, node.minHeight, node.z * cellZ},
        high{(node.x + node.cells) * cellX, node.maxHeight, (node.z + node.cells) * cellZ};
    if (!frustum.visibleBox((low + high) * .5f, (high - low) * .5f, frame.terrainRelative)) {
        ++stats.culled;
        return;
    }
    auto axis = [](float p, float lo, float hi) { return std::max({lo - p, 0.f, p - hi}); };
    const Vec3 delta{axis(frame.cameraLocal.x, low.x, high.x),
                     axis(frame.cameraLocal.y, low.y, high.y),
                     axis(frame.cameraLocal.z, low.z, high.z)};
    // Refine all four children together: disjoint coverage, no parent/child
    // overlap or quadrant masks. A coarser neighbour starts at the fine level's
    // morph-end distance, so vertices along their common edge fully collapse.
    if (node.level && dot(delta, delta) < distancesSquared_[node.level - 1]) {
        for (auto child : node.children) {
            selectNode(child, frame, frustum, stats);
        }
        return;
    }
    ++stats.visibleNodes;
    auto& out = instances_[node.level];
    // Maximum disjoint node count per level was reserved at load, not per frame.
    if (out.size() == out.capacity()) {
        throw std::runtime_error("CDLOD selection capacity exceeded");
    }
    const float inv = 1.f / (c.resolution - 1);
    out.push_back({node.x * inv,
                   node.z * inv,
                   node.cells * inv,
                   node.level + 1 == instances_.size() ? 0.f : distances_[node.level]});
    ++stats.instances;
}
void Tree::select(const Frame& frame, Counters& stats) {
    const ViewFrustum frustum(frame.viewProjectionRelative);
    select(frame, frustum, stats);
}
void Tree::select(const Frame& frame, const ViewFrustum& frustum, Counters& stats) {
    stats.tested = stats.culled = stats.visibleNodes = stats.instances = stats.drawCalls = 0;
    for (auto& list : instances_) {
        list.clear();
    }
    if (!nodes_.empty()) {
        selectNode(0, frame, frustum, stats);
    }
}
namespace {
const char* vertexShader = R"GLSL(#version 330 core
layout(location=0) in vec2 aGrid;
layout(location=1) in vec4 aPatch;
layout(std140) uniform TerrainFrame {
    mat4 uVP; mat4 uModel; mat4 uNormal;
    vec4 uCamera; vec4 uTerrain; vec4 uMeta; vec4 uLight;
    vec4 uPlanes[6];
};
uniform sampler2D uHeight;
out vec3 vNormal;out float vHeight;
float heightAt(ivec2 p) {
    int last=int(uMeta.x)-1;
    return mix(uTerrain.z,uTerrain.w,texelFetch(uHeight,clamp(p,ivec2(0),ivec2(last)),0).r);
}
void main() {
    float last=uMeta.x-1.0;
    vec2 fine=(aPatch.xy+aGrid/uMeta.y*aPatch.z)*last;
    // Odd grid vertices slide onto even vertices of the next coarser lattice.
    // Node offsets/sizes are power-of-two aligned, including all shared edges.
    vec2 coarse=(aPatch.xy+floor(aGrid*0.5)*2.0/uMeta.y*aPatch.z)*last;
    float y=heightAt(ivec2(round(fine)));
    vec3 finePosition=vec3(fine.x/last*uTerrain.x,y,fine.y/last*uTerrain.y);
    float morph=0.0;
    if(aPatch.w>0.0) morph=clamp((distance(finePosition,uCamera.xyz)/aPatch.w-uMeta.z)/(1.0-uMeta.z),0.0,1.0);
    vec2 samplePos=mix(fine,coarse,morph);
    // Interpolate endpoint heights explicitly. Integer-fetching a rounded
    // intermediate coordinate would produce visible height steps while morphing.
    float finalHeight=mix(y,heightAt(ivec2(round(coarse))),morph);
    ivec2 p=ivec2(round(samplePos));int edge=int(last);
    int x0=max(p.x-1,0),x1=min(p.x+1,edge),z0=max(p.y-1,0),z1=min(p.y+1,edge);
    vec3 n=vec3(-(heightAt(ivec2(x1,p.y))-heightAt(ivec2(x0,p.y)))/max(float(x1-x0)*uTerrain.x/last,0.000001),1.0,
                -(heightAt(ivec2(p.x,z1))-heightAt(ivec2(p.x,z0)))/max(float(z1-z0)*uTerrain.y/last,0.000001));
    vNormal=normalize(mat3(uNormal)*n);
    vHeight=(finalHeight-uTerrain.z)/max(uTerrain.w-uTerrain.z,0.000001);
    gl_Position=uVP*uModel*vec4(samplePos.x/last*uTerrain.x,finalHeight,samplePos.y/last*uTerrain.y,1.0);
})GLSL";
const char* fragmentShader = R"GLSL(#version 330 core
in vec3 vNormal;in float vHeight;out vec4 outColor;
layout(std140) uniform TerrainFrame {
    mat4 uVP; mat4 uModel; mat4 uNormal;
    vec4 uCamera; vec4 uTerrain; vec4 uMeta; vec4 uLight;
    vec4 uPlanes[6];
};
void main() {
    vec3 color=mix(vec3(0.15,0.28,0.10),vec3(0.55,0.50,0.38),smoothstep(0.2,0.75,vHeight));
    color=mix(color,vec3(0.87,0.89,0.9),smoothstep(0.8,1.0,vHeight));
    outColor=vec4(color*(0.22+0.78*max(dot(normalize(vNormal),uLight.xyz),0.0)),1.0);
})GLSL";
GLuint shader(GLenum type, const char* text) {
    const auto id = glCreateShader(type);
    glShaderSource(id, 1, &text, nullptr);
    glCompileShader(id);
    GLint ok = 0;
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        glGetShaderInfoLog(id, 2048, nullptr, log);
        glDeleteShader(id);
        throw std::runtime_error(std::string("CDLOD shader: ") + log);
    }
    return id;
}
struct alignas(16) Constants {
    Mat4 vp, model, normal;
    float camera[4], terrain[4], meta[4], light[4], planes[6][4];
};
} // namespace
void Renderer::shutdown() {
    for (auto& lod : lods_) {
        glDeleteVertexArrays(1, &lod.vao);
        GLuint buffers[]{lod.vertices, lod.indices, lod.instances};
        glDeleteBuffers(3, buffers);
    }
    lods_.clear();
    glDeleteProgram(program_);
    glDeleteTextures(1, &heightmap_);
    glDeleteBuffers(1, &constants_);
    glDeleteQueries(GLsizei(queries_.size()), queries_.data());
    queries_ = {};
    pending_ = {};
    queryIndex_ = 0;
    program_ = heightmap_ = constants_ = 0;
    tree_ = Tree{};
}
void Renderer::load(const Config& config, const std::uint16_t* heights) {
    shutdown();
    try {
        tree_.load(config, heights);
        const auto vs = shader(GL_VERTEX_SHADER, vertexShader);
        GLuint fs = 0;
        try {
            fs = shader(GL_FRAGMENT_SHADER, fragmentShader);
        } catch (...) {
            glDeleteShader(vs);
            throw;
        }
        program_ = glCreateProgram();
        glAttachShader(program_, vs);
        glAttachShader(program_, fs);
        glLinkProgram(program_);
        glDeleteShader(vs);
        glDeleteShader(fs);
        GLint ok = 0;
        glGetProgramiv(program_, GL_LINK_STATUS, &ok);
        if (!ok) {
            throw std::runtime_error("CDLOD shader link failed");
        }
        glUniformBlockBinding(program_, glGetUniformBlockIndex(program_, "TerrainFrame"), 0);
        glUseProgram(program_);
        glUniform1i(glGetUniformLocation(program_, "uHeight"), 0);
        glGenTextures(1, &heightmap_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, heightmap_);
        GLint alignment = 4;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D,
                     0,
                     GL_R16,
                     config.resolution,
                     config.resolution,
                     0,
                     GL_RED,
                     GL_UNSIGNED_SHORT,
                     heights);
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenBuffers(1, &constants_);
        glBindBuffer(GL_UNIFORM_BUFFER, constants_);
        glBufferData(GL_UNIFORM_BUFFER, sizeof(Constants), nullptr, GL_STREAM_DRAW);
        const unsigned grid = config.gridCells;
        std::vector<std::uint16_t> vertices, indices;
        vertices.reserve((grid + 1) * (grid + 1) * 2);
        indices.reserve(grid * grid * 6);
        for (unsigned z = 0; z <= grid; ++z) {
            for (unsigned x = 0; x <= grid; ++x) {
                vertices.push_back(std::uint16_t(x));
                vertices.push_back(std::uint16_t(z));
            }
        }
        for (unsigned z = 0; z < grid; ++z) {
            for (unsigned x = 0; x < grid; ++x) {
                const auto a = std::uint16_t(z * (grid + 1) + x), b = std::uint16_t(a + 1),
                           c = std::uint16_t(a + grid + 1), d = std::uint16_t(c + 1);
                indices.insert(indices.end(), {a, c, b, b, c, d});
            }
        }
        lods_.resize(tree_.instances().size());
        for (std::size_t level = 0; level < lods_.size(); ++level) {
            auto& lod = lods_[level];
            lod.count = GLsizei(indices.size());
            lod.capacity = tree_.instances()[level].capacity();
            glGenVertexArrays(1, &lod.vao);
            glBindVertexArray(lod.vao);
            glGenBuffers(1, &lod.vertices);
            glBindBuffer(GL_ARRAY_BUFFER, lod.vertices);
            glBufferData(GL_ARRAY_BUFFER,
                         vertices.size() * sizeof(vertices[0]),
                         vertices.data(),
                         GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 2, GL_UNSIGNED_SHORT, GL_FALSE, 4, nullptr);
            glGenBuffers(1, &lod.indices);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, lod.indices);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                         indices.size() * sizeof(indices[0]),
                         indices.data(),
                         GL_STATIC_DRAW);
            glGenBuffers(1, &lod.instances);
            glBindBuffer(GL_ARRAY_BUFFER, lod.instances);
            glBufferData(GL_ARRAY_BUFFER, lod.capacity * sizeof(Instance), nullptr, GL_STREAM_DRAW);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), nullptr);
            glVertexAttribDivisor(1, 1);
        }
        glGenQueries(GLsizei(queries_.size()), queries_.data());
        glBindVertexArray(0);
    } catch (...) {
        shutdown();
        throw;
    }
}
void Renderer::draw(const Frame& frame) {
    if (!program_) {
        return;
    }
    const ViewFrustum frustum(frame.viewProjectionRelative);
    tree_.select(frame, frustum, counters_);
    // Poll older queries, never wait for a result or nest an external timer.
    for (unsigned i = 0; i < queries_.size(); ++i) {
        if (pending_[i]) {
            GLint ready = 0;
            glGetQueryObjectiv(queries_[i], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (ready) {
                GLuint64 ns = 0;
                glGetQueryObjectui64v(queries_[i], GL_QUERY_RESULT, &ns);
                counters_.gpuMs = double(ns) / 1e6;
                counters_.gpuTimeAvailable = true;
                pending_[i] = false;
            }
        }
    }
    Constants data{};
    data.vp = frame.viewProjectionRelative;
    data.model = frame.terrainRelative;
    data.camera[0] = frame.cameraLocal.x;
    data.camera[1] = frame.cameraLocal.y;
    data.camera[2] = frame.cameraLocal.z;
    const auto& c = tree_.config();
    data.terrain[0] = c.sizeX;
    data.terrain[1] = c.sizeZ;
    data.terrain[2] = c.minHeight;
    data.terrain[3] = c.maxHeight;
    data.meta[0] = float(c.resolution);
    data.meta[1] = float(c.gridCells);
    data.meta[2] = c.morphStart;
    const auto light = normalize(frame.lightDirection);
    data.light[0] = light.x;
    data.light[1] = light.y;
    data.light[2] = light.z;
    for (unsigned i = 0; i < 6; ++i) {
        data.planes[i][0] = frustum.planes[i].a;
        data.planes[i][1] = frustum.planes[i].b;
        data.planes[i][2] = frustum.planes[i].c;
        data.planes[i][3] = frustum.planes[i].d;
    }
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    const auto& m = frame.terrainRelative;
    const float det = dot(Vec3{m.m[0], m.m[1], m.m[2]},
                          cross(Vec3{m.m[4], m.m[5], m.m[6]}, Vec3{m.m[8], m.m[9], m.m[10]}));
    glFrontFace(det < 0 ? GL_CW : GL_CCW);
    if (!std::isfinite(det) || std::abs(det) < 1e-20f) {
        return;
    }
    const Vec3 columns[]{
        cross(Vec3{m.m[4], m.m[5], m.m[6]}, Vec3{m.m[8], m.m[9], m.m[10]}) * (1 / det),
        cross(Vec3{m.m[8], m.m[9], m.m[10]}, Vec3{m.m[0], m.m[1], m.m[2]}) * (1 / det),
        cross(Vec3{m.m[0], m.m[1], m.m[2]}, Vec3{m.m[4], m.m[5], m.m[6]}) * (1 / det)};
    for (int i = 0; i < 3; ++i) {
        data.normal.m[i * 4] = columns[i].x;
        data.normal.m[i * 4 + 1] = columns[i].y;
        data.normal.m[i * 4 + 2] = columns[i].z;
    }

    glUseProgram(program_);
    glBindBuffer(GL_UNIFORM_BUFFER, constants_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(data), &data);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, constants_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, heightmap_);
    GLint external = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_CURRENT_QUERY, &external);
    const bool timed = timers_ && !external && !pending_[queryIndex_];
    if (timed) {
        glBeginQuery(GL_TIME_ELAPSED, queries_[queryIndex_]);
    }
    for (std::size_t level = 0; level < lods_.size(); ++level) {
        const auto& list = tree_.instances()[level];
        if (list.empty()) {
            continue;
        }
        const auto& lod = lods_[level];
        glBindVertexArray(lod.vao);
        glBindBuffer(GL_ARRAY_BUFFER, lod.instances);
        glBufferData(GL_ARRAY_BUFFER, lod.capacity * sizeof(Instance), nullptr, GL_STREAM_DRAW);
        glBufferSubData(GL_ARRAY_BUFFER, 0, list.size() * sizeof(Instance), list.data());
        glDrawElementsInstanced(
            GL_TRIANGLES, lod.count, GL_UNSIGNED_SHORT, nullptr, GLsizei(list.size()));
        ++counters_.drawCalls;
    }
    if (timed) {
        glEndQuery(GL_TIME_ELAPSED);
        pending_[queryIndex_] = true;
        queryIndex_ = (queryIndex_ + 1) % queries_.size();
    }
}
} // namespace Cdlod
