// Manual GL dispatcher exercise with stub deletion functions, no GPU/context.
#include "rendering/gl_object_cache.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <glad/gl.h>
#include <iostream>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t n) {
    ++allocations;
    if (auto* p = std::malloc(n ? n : 1)) {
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
void* operator new(std::size_t n, std::align_val_t value) {
    ++allocations;
    const auto alignment = static_cast<std::size_t>(value);
    if (n > SIZE_MAX - (alignment - 1)) {
        throw std::bad_alloc();
    }
#ifdef _WIN32
    auto* p = _aligned_malloc(n ? n : 1, alignment);
#else
    auto* p = std::aligned_alloc(alignment, ((n ? n : 1) + alignment - 1) & ~(alignment - 1));
#endif
    if (p) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t n, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(n, alignment);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    ::operator delete(p, alignment);
}
void operator delete(void* p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete(void* p, std::size_t, std::align_val_t a) noexcept {
    ::operator delete(p, a);
}

static unsigned buffers = 0, arrays = 0, programs = 0;
static void GLAD_API_PTR deleteBuffers(GLsizei n, const GLuint* ids) {
    for (int i = 0; i < n; ++i) {
        assert(ids[i] != 4);
        ++buffers;
    }
}
static void GLAD_API_PTR deleteArrays(GLsizei n, const GLuint*) {
    arrays += n;
}
static void GLAD_API_PTR deleteProgram(GLuint) {
    ++programs;
}
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto initial = budget.current();
    glad_glDeleteBuffers = deleteBuffers;
    glad_glDeleteVertexArrays = deleteArrays;
    glad_glDeleteProgram = deleteProgram;
    {
        GlObjectCache cache(4);
        const auto before = allocations.load();
        auto buffer = cache.adopt(GlObjectCache::Type::Buffer, 1, 1024);
        assert(buffer);
        auto shared = cache.adopt(GlObjectCache::Type::Buffer, 1, 1024);
        assert(shared.value == buffer.value);
        auto vao = cache.adopt(GlObjectCache::Type::VertexArray, 1);
        assert(vao && vao.value != buffer.value);
        auto program = cache.adopt(GlObjectCache::Type::Program, 1);
        assert(program && program.value != vao.value);
        assert(cache.stats().live == 3 && cache.stats().hits == 1 &&
               cache.stats().gpuBytes == 1024);
        assert(cache.resized(buffer, 2048) && cache.stats().gpuBytes == 2048);
        assert(cache.release(buffer));
        cache.pump(1);
        assert(!buffers);
        assert(cache.release(shared));
        cache.pump(1);
        assert(buffers == 1 && cache.stats().gpuBytes == 0);
        assert(!cache.retain(buffer));
        auto two = cache.adopt(GlObjectCache::Type::Buffer, 2, 20);
        auto three = cache.adopt(GlObjectCache::Type::Buffer, 3, 30);
        assert(two && three);
        assert(!cache.adopt(GlObjectCache::Type::Buffer, 4, 40)); // caller still owns object 4
        assert(cache.stats().live == 4 && cache.stats().gpuBytes == 50);
        cache.release(vao);
        cache.release(program);
        cache.release(two);
        cache.release(three);
        const auto deleted = buffers + arrays + programs;
        cache.pump(1);
        assert(buffers + arrays + programs == deleted + 1 && cache.stats().live == 3);
        cache.pump(3);
        assert(cache.stats().live == 0 && cache.stats().gpuBytes == 0);
        // Repeated warm adoption/release reuses generation slots, not the heap.
        for (unsigned i = 0; i < 1000; ++i) {
            auto h = cache.adopt(GlObjectCache::Type::Buffer, 8, 64);
            assert(h);
            cache.release(h);
            cache.pump(1);
        }
        assert(allocations.load() == before);
    }
    assert(buffers == 1003 && arrays == 1 && programs == 1 && budget.current() == initial);
    {
        GlObjectCache cache(1);
        auto h = cache.adopt(GlObjectCache::Type::Buffer, 9, 32);
        assert(h && cache.release(h) && !cache.resized(h, 99));
        auto revived = cache.adopt(GlObjectCache::Type::Buffer, 9, 32);
        assert(revived.value == h.value);
        cache.pump(1);
        assert(buffers == 1003);
        // Destructor drains remaining ownership while GL is current.
    }
    assert(buffers == 1004 && budget.current() == initial);
    {
        GlObjectCache empty(0);
        assert(!empty.adopt(GlObjectCache::Type::Buffer, 10));
    }
    assert(budget.current() == initial);
    std::cout
        << "GL_OWNERSHIP_OK shared refs; namespace isolation; last-release deletion; stale handle rejection; capacity failure; resize accounting; bounded pump; 1000 cycles without allocations; clean tracking (stub GL only)\n";
}
