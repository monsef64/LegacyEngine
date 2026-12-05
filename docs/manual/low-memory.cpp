// Manual developer exercise only; not a test target or CTest registration.
#include "memory/hot_data.hpp"
#include "memory/level_memory.hpp"
#include "memory/package.hpp"
#include "memory/pool.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
using namespace LowMemory;
namespace {
struct Backend {
    unsigned loads = 0, destroys = 0;
};
LoadResult load(void* context, ResourceKey, Payload& p, Arena& scratch) noexcept {
    ++static_cast<Backend*>(context)->loads;
    if (!scratch.take(256)) {
        return LoadResult::Failed;
    }
    p = {42, 64, 4096};
    return LoadResult::Ready;
}
void destroy(void* context, ResourceKey, Payload& p) noexcept {
    ++static_cast<Backend*>(context)->destroys;
    p = {};
}
struct Object {
    static int alive;
    int value;
    explicit Object(int n) : value(n) {
        ++alive;
    }
    ~Object() {
        --alive;
    }
};
int Object::alive = 0;
} // namespace
int main() {
    Budget b;
    b.logger = nullptr;
    {
        Arena frame(b, Tag::Frame, 8192);
        assert(frame.capacity() == 8192);
        assert(frame.take(3, 1));
        auto* aligned = frame.take(128, 64);
        assert(aligned && reinterpret_cast<std::uintptr_t>(aligned) % 64 == 0);
        assert(!frame.take(SIZE_MAX));
        frame.reset();
        assert(frame.used() == 0);
        Pool pool(b, Tag::Entities, 2, 32, 16);
        auto a = pool.acquire(), c = pool.acquire();
        assert(a && c && !pool.acquire());
        assert(pool.release(a));
        assert(!pool.get(a));
        auto d = pool.acquire();
        assert(d.value != a.value);
        assert(!pool.release(a));
        assert(pool.release(c));
        assert(pool.release(d));
        {
            ObjectPool<Object> objects(b, Tag::Entities, 4);
            auto h = objects.create(17);
            assert(objects.get(h)->value == 17);
        }
        assert(!Object::alive);
        auto particles = ParticleSoA::create(frame, 8);
        assert(particles.capacity == 8);
        particles.count = 1;
        particles.x[0] = particles.y[0] = particles.z[0] = 0;
        particles.vx[0] = 2;
        particles.vy[0] = particles.vz[0] = 0;
        particles.life[0] = 1;
        particles.rgba[0] = 0xffffffff;
        particles.update(.5f);
        assert(particles.x[0] == 1);
        particles.update(.5f);
        assert(particles.count == 0);
        frame.reset();
        Backend backend;
        {
            ResourceCache cache(b, frame, 8, load, destroy, &backend);
            const ResourceKey key{nameId("mesh/cube"), ResourceKind::Mesh};
            auto h = cache.request(key, 64);
            assert(h);
            auto shared = cache.request(key, 64);
            assert(h.value == shared.value);
            assert(!cache.get(h));
            cache.pump(1);
            assert(cache.get(h)->object == 42);
            assert(backend.loads == 1);
            {
                LevelMemory level(b, cache, 4096, 8);
                assert(level.hold(h));
                assert(level.arena().take(128));
                level.loaded();
                assert(level.steady() > 128);
                level.unload();
                assert(level.arena().capacity() == 0);
            }
            assert(cache.release(h) && cache.release(shared));
            cache.pump(1);
            assert(!cache.get(h));
            assert(backend.destroys == 1);
            assert(cache.stats().gpuBytes == 0);
            auto uploaded = cache.adopt({91, ResourceKind::Texture}, {88, 0, 2048});
            assert(uploaded && cache.get(uploaded)->object == 88);
            assert(!cache.adopt({91, ResourceKind::Texture}, {99, 0, 4096}));
            assert(cache.release(uploaded));
            cache.pump(1);
            assert(cache.stats().gpuBytes == 0);
            // Repeat steady-state cache/arena work. Callbacks use scratch only.
            for (unsigned i = 0; i < 100; ++i) {
                auto k = cache.request({i, ResourceKind::Texture}, 64);
                assert(k);
                cache.pump(1);
                assert(cache.get(k));
                cache.release(k);
                cache.pump(1);
            }
        }
        const unsigned char packed[]{0x32, 'a', 'b', 'c', 3, 0, 0x10, '!'}; // abcabcabc!
        char output[10]{};
        Package::Chunk chunk{packed, sizeof(packed), 10, 1};
        assert(Package::decode(chunk, output, sizeof(output)));
        assert(std::memcmp(output, "abcabcabc!", 10) == 0);
        chunk.decoded = 9;
        assert(!Package::decode(chunk, output, sizeof(output)));
        assert(!b.acquire(Tag::Textures, b.limit() + 1));
        // Manually exercise an actual read-only mapping, not just the decoder.
        const auto path = std::filesystem::path(".cache/low-memory-manual.lmpk");
        unsigned char bytes[48 + sizeof(packed)]{};
        std::memcpy(bytes, "LMPK", 4);
        bytes[4] = 1;
        bytes[8] = 1;
        bytes[16] = 7;
        bytes[20] = 1;
        bytes[24] = 48;
        bytes[32] = sizeof(packed);
        bytes[40] = 10;
        std::memcpy(bytes + 48, packed, sizeof(packed));
        {
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
        }
        {
            Package package;
            assert(package.open(path));
            Package::Chunk mapped;
            assert(package.chunk(7, mapped));
            assert(Package::decode(mapped, output, sizeof(output)));
            assert(!package.chunk(8, mapped));
        }
        std::filesystem::remove(path);
        std::string configError;
        assert(b.configure("config/memory-budget.ini", configError));
    }
    assert(b.clean());
    std::puts(
        "LOW_MEMORY_MANUAL_OK arena alignment/reset; pool stale handles/destructors; cache sharing/release/100 cycles; level unload; LZ4; budget clean");
}
