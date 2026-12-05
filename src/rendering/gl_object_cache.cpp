#include "rendering/gl_object_cache.hpp"
#include "memory/tracked_allocator.hpp"
#include <glad/gl.h>
GlObjectCache::GlObjectCache(std::uint32_t capacity) noexcept
    : scratch_(LowMemory::coreBudget(), LowMemory::Tag::Core, 64),
      cache_(LowMemory::coreBudget(), scratch_, capacity, unusedLoad, destroy) {}
GlObjectCache::~GlObjectCache() {
    if (domain_) {
        domain_->invalidate(); // before forced context-current cache destruction
    }
}
LowMemory::ResourceLease GlObjectCache::lease(std::uint32_t key,
                                              std::array<LowMemory::Handle, 4> handles) {
    if (!domain_) {
        domain_ = std::allocate_shared<LowMemory::LeaseDomain>(
            LowMemory::TrackedAllocator<LowMemory::LeaseDomain, LowMemory::Tag::Core>{});
        domain_->cache = &cache_;
    }
    return {domain_, handles, key};
}
LowMemory::LoadResult GlObjectCache::unusedLoad(void*,
                                                LowMemory::ResourceKey,
                                                LowMemory::Payload&,
                                                LowMemory::Arena&) noexcept {
    return LowMemory::LoadResult::Failed;
}
void GlObjectCache::destroy(void*, LowMemory::ResourceKey key, LowMemory::Payload& p) noexcept {
    const auto object = static_cast<GLuint>(p.object);
    switch (static_cast<Type>(key.id >> 30)) {
    case Type::Buffer:
        glDeleteBuffers(1, &object);
        break;
    case Type::VertexArray:
        glDeleteVertexArrays(1, &object);
        break;
    case Type::Program:
        glDeleteProgram(object);
        break;
    case Type::Texture:
        glDeleteTextures(1, &object);
        break;
    }
    p = {};
}
LowMemory::Handle
GlObjectCache::adopt(Type type, std::uint32_t object, std::size_t bytes) noexcept {
    if (!object || static_cast<unsigned>(type) > static_cast<unsigned>(Type::Texture)) {
        return {};
    }
    const auto kind = type == Type::Program   ? LowMemory::ResourceKind::Shader
                      : type == Type::Texture ? LowMemory::ResourceKind::Texture
                                              : LowMemory::ResourceKind::Mesh;
    const auto prefix = static_cast<std::uint32_t>(type) << 30;
    auto existing = cache_.findPayload(kind, object, 0xc0000000u, prefix);
    if (existing) {
        return cache_.retain(existing) ? existing : LowMemory::Handle{};
    }
    if (serial_ == 0x3fffffffu) {
        return {}; // never wrap an active object key
    }
    return cache_.adopt({prefix | ++serial_, kind}, {object, 0, bytes});
}
bool GlObjectCache::retain(LowMemory::Handle h) noexcept {
    return cache_.retain(h);
}
bool GlObjectCache::release(LowMemory::Handle h) noexcept {
    return cache_.release(h);
}
bool GlObjectCache::resized(LowMemory::Handle h, std::size_t bytes) noexcept {
    return cache_.reportGpuBytes(h, bytes);
}
void GlObjectCache::pump(std::uint32_t operations) noexcept {
    cache_.pump(operations);
}
