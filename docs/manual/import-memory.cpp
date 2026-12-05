// Manual real Assimp OBJ import ownership exercise; not an automated target.
#include "project/json_io.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto blocks = budget.usage(LowMemory::Tag::Documents).blocks;
    const auto root = std::filesystem::path(".cache/import-memory-fixtures");
    std::filesystem::create_directories(root);
    std::ofstream(root / "triangle.obj")
        << "mtllib triangle.mtl\no Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl Test\nf 1/1 2/2 3/3\n";
    std::ofstream(root / "triangle.mtl") << "newmtl Test\nKd 0.3 0.6 0.9\nmap_Kd pixel.tga\n";
    {
        unsigned char tga[21]{};
        tga[2] = 2;
        tga[12] = tga[14] = 1;
        tga[16] = 24;
        tga[18] = 255;
        std::ofstream out(root / "pixel.tga", std::ios::binary);
        out.write(reinterpret_cast<const char*>(tga), sizeof(tga));
    }
    {
        auto document = decodeSourceModel(root / "triangle.obj");
        assert(document.at("version") == 2 && document.at("parts").size() == 1);
        bool foundImage = false;
        for (const auto& member : document.at("embeddedAssets")) {
            if (member.value("format", std::string{}) == "LegacyEngineImage") {
                assert(member.at("hex").get_ref<const std::string&>().size() == 42);
                foundImage = true;
            }
        }
        assert(foundImage && budget.current() > baseline);
    }
    assert(budget.current() == baseline &&
           budget.usage(LowMemory::Tag::Documents).blocks == blocks);
    {
        const auto remaining = budget.usage(LowMemory::Tag::Documents).limit -
                               budget.usage(LowMemory::Tag::Documents).current;
        assert(budget.acquire(LowMemory::Tag::Documents, remaining));
        bool rejected = false;
        try {
            decodeSourceModel(root / "triangle.obj");
        } catch (const std::bad_alloc&) {
            rejected = true;
        }
        budget.release(LowMemory::Tag::Documents, remaining);
        assert(rejected && budget.current() == baseline);
    }

    std::cout
        << "IMPORT_MEMORY_OK real OBJ/material/texture decode; generated member preservation; clean tracked bytes/blocks (Assimp internals excluded)\n";
}
