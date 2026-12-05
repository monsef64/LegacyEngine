// Manual GL-dispatch copy check with CPU-backed fake buffers; not a GPU test.
#include "rendering/buffer_upload.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>
static std::vector<unsigned char> vertexBuffer, indexBuffer;
static GLuint bound = 0;
static GLenum error = GL_NO_ERROR;
static bool failNext = false;
static void GLAD_API_PTR bind(GLenum target, GLuint buffer) {
    assert(target == GL_COPY_WRITE_BUFFER);
    bound = buffer;
}
static void GLAD_API_PTR copy(GLenum target,
                              GLintptr offset,
                              GLsizeiptr count,
                              const void* source) {
    assert(target == GL_COPY_WRITE_BUFFER && (bound == 1 || bound == 2));
    if (failNext) {
        failNext = false;
        error = GL_OUT_OF_MEMORY;
        return;
    }
    auto& output = bound == 1 ? vertexBuffer : indexBuffer;
    assert(offset >= 0 && count > 0 && std::size_t(offset) + std::size_t(count) <= output.size());
    std::memcpy(output.data() + offset, source, std::size_t(count));
}
static GLenum GLAD_API_PTR getError() {
    const auto result = error;
    error = GL_NO_ERROR;
    return result;
}
int main() {
    glad_glBindBuffer = bind;
    glad_glBufferSubData = copy;
    glad_glGetError = getError;
    std::vector<unsigned char> vertices(1024 * 1024 + 37, 17), indices(300003, 91);
    vertexBuffer.resize(vertices.size());
    indexBuffer.resize(indices.size());
    Streaming::Budget budget;
    budget.limits.bytes = 128 * 1024;
    budget.limits.operations = 1;
    budget.limits.time = std::chrono::hours(1);
    UploadProgress progress;
    auto step = [&] {
        return copyModelBufferSlice(progress,
                                    1,
                                    vertices.data(),
                                    vertices.size(),
                                    2,
                                    indices.data(),
                                    indices.size(),
                                    budget);
    };
    failNext = true;
    bool failed = false;
    try {
        step();
    } catch (const std::runtime_error&) {
        failed = true;
    }
    assert(failed && progress.copied() == 0 && bound == 0);
    bool complete = false;
    for (unsigned frames = 0; !complete; ++frames) {
        assert(frames < 100);
        budget.beginFrame();
        complete = step();
        assert(budget.stats().bytes <= budget.limits.bytes && budget.stats().oversizedBytes == 0 &&
               bound == 0);
    }
    assert(vertexBuffer == vertices && indexBuffer == indices);
    assert(step()); // completed result does no more GL work
    std::cout
        << "BUFFER_UPLOAD_OK stub GL dispatch; bounded copies; vertex/index offsets; failed-copy noncommit; exact contents; unbound transfer target\n";
}
