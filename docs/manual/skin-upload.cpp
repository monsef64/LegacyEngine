// Real GpuSkinning staging through CPU-backed stub GL dispatch, no GPU context.
#include "rendering/gpu_skinning.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <map>
static std::map<GLuint, std::vector<unsigned char>> buffers;
static GLuint nextBuffer = 0, boundArray = 0, boundTexture = 0, boundCopy = 0;
static unsigned arrays = 0, textures = 0;
static bool failCopy = false;
static GLenum pendingError = GL_NO_ERROR;
static void GLAD_API_PTR genBuffers(GLsizei n, GLuint* out) {
    while (n--) {
        *out = ++nextBuffer;
        buffers.emplace(*out++, std::vector<unsigned char>{});
    }
}
static void GLAD_API_PTR bindBuffer(GLenum target, GLuint value) {
    if (target == GL_ARRAY_BUFFER) {
        boundArray = value;
    } else if (target == GL_TEXTURE_BUFFER) {
        boundTexture = value;
    } else {
        assert(target == GL_COPY_WRITE_BUFFER);
        boundCopy = value;
    }
}
static void GLAD_API_PTR data(GLenum target, GLsizeiptr size, const void* source, GLenum) {
    assert(source == nullptr);
    buffers.at(target == GL_ARRAY_BUFFER ? boundArray : boundTexture).resize(std::size_t(size));
}
static void GLAD_API_PTR subdata(GLenum target,
                                 GLintptr offset,
                                 GLsizeiptr count,
                                 const void* source) {
    assert(target == GL_COPY_WRITE_BUFFER);
    if (failCopy) {
        failCopy = false;
        pendingError = GL_OUT_OF_MEMORY;
        return;
    }
    auto& output = buffers.at(boundCopy);
    assert(std::size_t(offset) + std::size_t(count) <= output.size());
    std::memcpy(output.data() + offset, source, std::size_t(count));
}
static void GLAD_API_PTR genArrays(GLsizei n, GLuint* out) {
    while (n--) {
        *out++ = ++arrays;
    }
}
static void GLAD_API_PTR genTextures(GLsizei n, GLuint* out) {
    while (n--) {
        *out++ = ++textures;
    }
}
static void GLAD_API_PTR deleteBuffers(GLsizei n, const GLuint* ids) {
    while (n--) {
        buffers.erase(*ids++);
    }
}
static void GLAD_API_PTR deleteArrays(GLsizei n, const GLuint*) {
    arrays -= unsigned(n);
}
static void GLAD_API_PTR deleteTextures(GLsizei n, const GLuint*) {
    textures -= unsigned(n);
}
static void GLAD_API_PTR bindArray(GLuint) {}
static void GLAD_API_PTR enable(GLuint) {}
static void GLAD_API_PTR attribute(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) {}
static void GLAD_API_PTR integerAttribute(GLuint, GLint, GLenum, GLsizei, const void*) {}
static void GLAD_API_PTR bindTexture(GLenum, GLuint) {}
static void GLAD_API_PTR texBuffer(GLenum, GLenum, GLuint) {}
static void GLAD_API_PTR getInteger(GLenum, GLint* value) {
    *value = 65536;
}
static GLenum GLAD_API_PTR getError() {
    const auto result = pendingError;
    pendingError = GL_NO_ERROR;
    return result;
}
int main() {
    LowMemory::coreBudget().logger = nullptr;
    glad_glGenBuffers = genBuffers;
    glad_glBindBuffer = bindBuffer;
    glad_glBufferData = data;
    glad_glBufferSubData = subdata;
    glad_glDeleteBuffers = deleteBuffers;
    glad_glGenVertexArrays = genArrays;
    glad_glBindVertexArray = bindArray;
    glad_glDeleteVertexArrays = deleteArrays;
    glad_glEnableVertexAttribArray = enable;
    glad_glVertexAttribPointer = attribute;
    glad_glVertexAttribIPointer = integerAttribute;
    glad_glGenTextures = genTextures;
    glad_glBindTexture = bindTexture;
    glad_glTexBuffer = texBuffer;
    glad_glDeleteTextures = deleteTextures;
    glad_glGetIntegerv = getInteger;
    glad_glGetError = getError;
    auto& budget = Streaming::shared();
    const auto limits = budget.limits;
    budget.limits.bytes = 64 * 1024;
    budget.limits.operations = 1;
    budget.limits.time = std::chrono::hours(1);
    auto source = [] {
        GpuSkinning::PreparedSource result;
        result.data.resize(12000, Vertex{{1, 2, 3}, {0, 1, 0}, .5f, .25f});
        result.ranges.resize(24000, 19);
        result.influences.resize(24000, .75f);
        return result;
    };
    {
        GpuSkinning skin;
        auto original = source();
        std::vector<unsigned char> expected[3];
        auto save = [](auto& out, const auto& values) {
            const auto* begin = reinterpret_cast<const unsigned char*>(values.data());
            out.assign(begin, begin + values.size() * sizeof(values[0]));
        };
        save(expected[0], original.data);
        save(expected[1], original.ranges);
        save(expected[2], original.influences);
        const auto bytes = expected[0].size() + expected[1].size() + expected[2].size();
        skin.publishSource("actor", std::move(original));
        bool ready = false;
        for (unsigned frame = 0; !ready; ++frame) {
            assert(frame < 30);
            budget.beginFrame();
            try {
                skin.prepareUpload("actor");
                ready = true;
            } catch (const ResourceBudget::Deferred&) {
            }
            assert(budget.stats().bytes <= budget.limits.bytes && budget.stats().operations <= 1);
            assert(budget.stats().oversizedBytes == 0);
        }
        assert(skin.gpuBytes() == bytes && skin.pendingGpuBytes() == 0);
        assert(buffers.at(1) == expected[0] && buffers.at(2) == expected[1] &&
               buffers.at(3) == expected[2]);
        skin.evict("actor", 0);
        assert(buffers.empty() && !arrays && !textures);
        skin.publishSource("cancel", source());
        budget.beginFrame();
        try {
            skin.prepareUpload("cancel");
        } catch (const ResourceBudget::Deferred&) {
        }
        assert(!buffers.empty());
        skin.clear();
        assert(buffers.empty() && !arrays && !textures && skin.cpuBytes() == 0 &&
               skin.gpuBytes() == 0);
        skin.publishSource("failure", source());
        budget.beginFrame();
        try {
            skin.prepareUpload("failure");
        } catch (const ResourceBudget::Deferred&) {
        }
        assert(skin.gpuBytes() == bytes && skin.pendingGpuBytes() == 0);
        budget.beginFrame();
        failCopy = true;
        bool rejected = false;
        try {
            skin.prepareUpload("failure");
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        assert(rejected && buffers.empty() && !arrays && !textures);
        assert(skin.gpuBytes() == 0 && skin.pendingGpuBytes() == bytes);
        budget.beginFrame();
        try {
            skin.prepareUpload("failure");
        } catch (const ResourceBudget::Deferred&) {
        }
        assert(!buffers.empty());
        assert(skin.evictOneUnprotectedIf([](const auto&) { return false; }));
        assert(buffers.empty() && !arrays && !textures && skin.cpuBytes() == 0);
    }
    budget.limits = limits;
    budget.beginFrame();
    std::cout
        << "SKIN_UPLOAD_OK real staged source API; three exact streams; operations=1; strict byte caps; evict and partial-clear cleanup (stub GL)\n";
}
