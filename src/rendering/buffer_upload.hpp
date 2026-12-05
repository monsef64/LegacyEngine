#pragma once
#include "core/upload_progress.hpp"
#include <glad/gl.h>

// Owner-thread GL 3.3 copy stage only. The caller owns fully allocated private
// buffers and retains CPU data until this returns true. No GPU allocation here.
inline bool copyModelBufferRange(UploadProgress& progress,
                                 GLuint vertexBuffer,
                                 const void* vertices,
                                 std::size_t vertexBytes,
                                 GLuint indexBuffer,
                                 const void* indices,
                                 std::size_t indexBytes,
                                 std::size_t bytes) {
    if (indexBytes > SIZE_MAX - vertexBytes) {
        throw std::length_error("Model upload size overflow");
    }
    const auto total = vertexBytes + indexBytes;
    if (progress.copied() == total && !bytes) {
        return true;
    }
    const bool vertexStream = progress.copied() < vertexBytes;
    const auto boundary = vertexStream ? vertexBytes : total;
    if (progress.copied() > boundary || !bytes || bytes > boundary - progress.copied() ||
        bytes > 1024 * 1024) {
        throw std::logic_error("Invalid admitted model copy range");
    }
    const auto buffer = vertexStream ? vertexBuffer : indexBuffer;
    const auto* source = static_cast<const unsigned char*>(vertexStream ? vertices : indices);
    if (!buffer || !source) {
        throw std::logic_error("Missing model upload source/buffer");
    }
    const auto offset = progress.copied() - (vertexStream ? 0 : vertexBytes);
    // COPY_WRITE does not mutate an unrelated VAO's element-array binding.
    glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
    glBufferSubData(GL_COPY_WRITE_BUFFER, GLintptr(offset), GLsizeiptr(bytes), source + offset);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Model buffer upload failed");
    }
    progress.commit(bytes); // a failed operation can never skip a range on retry
    return progress.copied() == total;
}

// Standalone copy admission; orchestration may instead admit one ticket covering
// setup+copy+publication and call copyModelBufferRange with those prepaid bytes.
inline bool copyModelBufferSlice(UploadProgress& progress,
                                 GLuint vertexBuffer,
                                 const void* vertices,
                                 std::size_t vertexBytes,
                                 GLuint indexBuffer,
                                 const void* indices,
                                 std::size_t indexBytes,
                                 Streaming::Budget& budget = Streaming::shared()) {
    if (indexBytes > SIZE_MAX - vertexBytes) {
        throw std::length_error("Model upload size overflow");
    }
    const auto total = vertexBytes + indexBytes;
    if (progress.copied() == total) {
        return true;
    }
    const auto boundary = progress.copied() < vertexBytes ? vertexBytes : total;
    const auto bytes = progress.next(total, boundary, budget);
    Streaming::Work work(bytes, budget);
    return copyModelBufferRange(
        progress, vertexBuffer, vertices, vertexBytes, indexBuffer, indices, indexBytes, bytes);
}
