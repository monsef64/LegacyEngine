// Manual stub-GL + live ECS snapshot lease-lifetime exercise; no test target.
#include "core/components.hpp"
#include "rendering/gl_object_cache.hpp"
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <future>
#include <glad/gl.h>
#include <iostream>
#include <new>
#include <thread>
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

static bool context = true;
static unsigned deleted = 0;
static void GLAD_API_PTR removeObjects(GLsizei n, const GLuint*) {
    assert(context);
    deleted += n;
}
static void GLAD_API_PTR removeProgram(GLuint) {
    assert(context);
    ++deleted;
}
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    glad_glDeleteBuffers = removeObjects;
    glad_glDeleteVertexArrays = removeObjects;
    glad_glDeleteProgram = removeProgram;
    glad_glDeleteTextures = removeObjects;
    LowMemory::ResourceLease late;
    {
        GlObjectCache cache(8);
        auto vao = cache.adopt(GlObjectCache::Type::VertexArray, 1);
        auto vbo = cache.adopt(GlObjectCache::Type::Buffer, 1, 128);
        auto ebo = cache.adopt(GlObjectCache::Type::Buffer, 2, 64);
        bool failed = false;
        try {
            auto invalid = cache.lease(8, {vao, LowMemory::Handle::make(7, 99), {}});
        } catch (const std::runtime_error&) {
            failed = true;
        }
        assert(failed && cache.references(vao) == 1); // partial retain rollback
        {
            World world;
            const auto entity = world.create();
            auto& component = world.add(entity, MeshRenderer{});
            component.mesh = {7};
            component.meshLease = cache.lease(7, {vao, vbo, ebo});
            assert(cache.references(vao) == 2 && cache.owns(component.meshLease, 7));
            auto undo = world.snapshot();
            assert(cache.references(vao) == 3);
            world.destroy(entity);
            assert(cache.references(vao) == 2);
            cache.release(vao);
            cache.release(vbo);
            cache.release(ebo);
            cache.pump(8);
            assert(deleted == 0 && cache.references(vao) == 1); // Undo is the last owner
            world.restore(*undo);
            assert(cache.references(vao) == 2);
            undo.reset();
            assert(cache.references(vao) == 1);
            const auto before = allocations.load();
            for (unsigned i = 0; i < 1000; ++i) {
                auto a = world.get<MeshRenderer>(entity).meshLease;
                LowMemory::ResourceLease b;
                b = a;
                auto c = std::move(b);
                c = c;
                a = std::move(c);
                assert(cache.references(vao) == 2);
            }
            assert(allocations.load() == before && cache.references(vao) == 1);
            late = world.get<MeshRenderer>(entity).meshLease;
        }
        assert(cache.references(vao) == 1);
        cache.pump(8);
        assert(deleted == 0);
        late = {};
        cache.pump(8);
        assert(deleted == 3 && cache.stats().live == 0);
        // Domain outlives cache through a retained consumer; teardown still frees GL.
        auto h = cache.adopt(GlObjectCache::Type::Buffer, 3, 16);
        late = cache.lease(99, {h, {}, {}});
        cache.release(h);
    }
    assert(deleted == 4 && !late);
    context = false;
    auto stale = late;
    late = {};
    stale = {}; // no GL, no dangling-cache dereference
    assert(budget.current() == baseline);
    context = true;
    {
        GlObjectCache cache(8);
        std::array<LowMemory::Handle, 4> handles = {cache.adopt(GlObjectCache::Type::Buffer, 10),
                                                    cache.adopt(GlObjectCache::Type::Buffer, 11),
                                                    cache.adopt(GlObjectCache::Type::Texture, 10),
                                                    cache.adopt(GlObjectCache::Type::Program, 10)};
        auto textures = cache.lease(123, handles);
        for (auto h : handles) {
            assert(cache.references(h) == 2);
            cache.release(h);
        }
        const auto count = deleted;
        cache.pump(8);
        assert(deleted == count);
        const auto before = allocations.load();
        for (unsigned i = 0; i < 1000; ++i) {
            auto snapshot = textures;
            assert(cache.references(handles[3]) == 2);
        }
        assert(allocations.load() == before);
        std::thread worker([copy = textures]() mutable {
            for (unsigned i = 0; i < 1000; ++i) {
                auto local = copy;
                assert(local);
            }
        });
        for (unsigned i = 0; i < 1000; ++i) {
            cache.pump(1);
        }
        worker.join();
        textures = {};
        cache.pump(8);
        assert(deleted == count + 4);
    }
    assert(budget.current() == baseline);
    std::promise<void> destroyed;
    std::thread lateWorker;
    {
        GlObjectCache cache(2);
        auto h = cache.adopt(GlObjectCache::Type::Texture, 99);
        auto owner = cache.lease(9, {h, {}, {}, {}});
        cache.release(h);
        lateWorker =
            std::thread([copy = std::move(owner), ready = destroyed.get_future()]() mutable {
                ready.wait();
                auto again = copy;
                assert(!again);
                copy = {};
                again = {};
            });
    }
    context = false;
    destroyed.set_value();
    lateWorker.join();
    assert(budget.current() == baseline);
    context = true;
    {
        GlObjectCache cache(8);
        auto h = cache.adopt(GlObjectCache::Type::Texture, 111);
        const auto before = deleted;
        {
            World world;
            auto e = world.create();
            auto lease = [&] { return cache.lease(111, {h, {}, {}, {}}); };
            world.add(e, ParticleSystem{}).textureLease = lease();
            world.add(e, Decal{}).textureLease = lease();
            world.add(e, LightShafts{}).textureLease = lease();
            world.add(e, SpotLight{}).cookieLease = lease();
            world.add(e, Skybox{}).assetLease = lease();
            auto& terrain = world.add(e, Terrain{});
            terrain.data->layers[0].textureLease = lease();
            terrain.data->lightmapLease = lease();
            auto snapshot = world.snapshot();
            world.destroy(e);
            cache.release(h);
            cache.pump(8);
            assert(deleted == before);
            std::thread releaseSnapshot([owned = std::move(snapshot)]() mutable { owned.reset(); });
            releaseSnapshot.join();
            cache.pump(8);
            assert(deleted == before + 1);
        }
    }
    {
        GlObjectCache cache(8);
        const auto h = cache.adopt(GlObjectCache::Type::Texture, 112);
        Skybox sky;
        sky.hdr = "textures/a_long_panorama_name_for_selection_tracking.hdr";
        sky.reconcileAssetSelection();
        sky.assetLease = cache.lease(112, {h, {}, {}, {}});
        auto snapshot = sky;
        const auto count = allocations.load();
        for (int i = 0; i < 1000; ++i) {
            sky.reconcileAssetSelection();
        }
        assert(allocations.load() == count && sky.assetLease);
        sky.hdr = "textures/a_different_panorama.hdr";
        sky.reconcileAssetSelection();
        assert(!sky.assetLease && snapshot.assetLease);
        cache.release(h);
        const auto before = deleted;
        cache.pump(8);
        assert(deleted == before);
        snapshot.assetLease = {};
        cache.pump(8);
        assert(deleted == before + 1);
    }
    assert(budget.current() == baseline);
    std::cout
        << "RESOURCE_LEASES_OK ECS snapshot/restore/last-owner lifetime; 1000 copy/move cycles without global-new; deferred deletion; forced context-current teardown; late snapshot destruction safe; worker copy/release vs pump; worker release after teardown; texture/program namespace isolation; auxiliary component snapshots; selection edits preserve snapshot/1000 unchanged reconciliations without global-new; clean tracking (stub GL)\n";
}
