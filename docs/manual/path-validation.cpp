// Steady-state path validation must not allocate, even for long asset names.
#include "rendering/skybox.hpp"
#include <atomic>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
static std::atomic<std::size_t> allocations{0};
void* operator new(std::size_t size) {
    ++allocations;
    if (auto* result = std::malloc(size ? size : 1)) {
        return result;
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
    const std::string prefix = "Textures/" + std::string(240, 'x') + "/";
    MaterialProperties material;
    material.texture = prefix + "diffuse.PnG";
    material.normalMap = prefix + "normal.JPEG";
    Skybox sky;
    sky.hdr = prefix + "panorama.HDR";
    sky.cubemap = prefix + "night.cubemap";
    sky.right = material.texture;
    sky.reconcileAssetSelection();
    const auto before = allocations.load();
    for (unsigned i = 0; i < 10000; ++i) {
        assert(validMaterial(material));
        assert(validSkybox(sky));
        sky.reconcileAssetSelection();
    }
    assert(allocations.load() == before);
    assert(materialPathValid(""));
    assert(materialTexturePath(""));
    assert(materialTexturePath("a/b.JpG"));
    assert(!materialTexturePath("a/.png"));
    assert(!materialTexturePath("a.png/hidden"));
    assert(!materialTexturePath("a.png/"));
    assert(!materialPathValid("a/../b.png"));
    assert(!materialPathValid("a\\..\\b.png"));
    assert(!materialPathValid("/a.png"));
    assert(!materialPathValid("\\a.png"));
    assert(!materialPathValid("C:a.png"));
    assert(!materialPathValid("C:\\a.png"));
    assert(!materialPathValid(std::string("a\0.png", 6)));
    assert(!materialPathValid(std::string(4097, 'x')));
    sky.cubemap = "night.CUBEMAP"; // preserve case-sensitive cubemap suffix policy
    assert(!validSkybox(sky));
    std::cout
        << "PATH_VALIDATION_OK 10000 warm material/skybox/selection checks without global-new; portable traversal rejection; extension policies\n";
}
