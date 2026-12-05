// Native export builder -> lazy mounted VFS fixture. Run the resulting player
// with --validate-package for the separate-process, display-free integrity check.
#include "project/game_export.hpp"
#include "project/project_io.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: export-runtime PLAYER_TEMPLATE ENGINE_DATA\n";
        return 2;
    }
    const auto fixture = std::filesystem::absolute(".cache/export-runtime-manual");
    std::filesystem::remove_all(fixture);
    AssetManager assets;
    assets.root = fixture / "Project" / "Assets";
    std::filesystem::create_directories(assets.root / "Scripts");
    std::filesystem::create_directories(assets.root / "Data");
    std::filesystem::create_directories(fixture / "Project" / "Settings");
    {
        std::ofstream out(assets.root / "Scripts/ping.luau");
        out << "print('export probe')\n";
    }
    {
        std::ofstream out(assets.root / "Data/large.bin", std::ios::binary);
        for (unsigned i = 0; i < 1024 * 1024 + 79; ++i) {
            out.put(char(i % 251));
        }
    }
    {
        std::ofstream out(assets.root / "unused.bin");
        out << "must not export";
    }
    writeJsonFile(fixture / "Project/Settings/ExportAssets.json",
                  Json{{"include", Json::array({"Data/large.bin"})}});
    World world;
    const auto entity = world.create();
    world.add(entity, Transform{});
    LuauScript script;
    script.path = "Scripts/ping.luau";
    world.add(entity, std::move(script));
    const auto scene = ProjectIO::encode(world, "", OrbitCamera{}, ProjectIO::Meshes{});
    GameExport::Settings settings;
    settings.name = "ExportProbe";
    settings.version = "1.0.0";
    settings.player = std::filesystem::absolute(argv[1]).string();
    settings.icon = (std::filesystem::absolute(argv[2]) / "particles/fire.png").string();
    settings.output = (fixture / "Output").string();
    GameExport::build(settings, assets, scene, std::filesystem::absolute(argv[2]));
#ifdef _WIN32
    const auto executable = fixture / "Output/ExportProbe.exe";
#else
    const auto executable = fixture / "Output/ExportProbe";
#endif
    {
        GameExport::Mounted mounted;
        GameExport::mount(executable, mounted);
        AssetManager runtime;
        runtime.root = mounted.root / "Assets"; // exercise root-only registry bridge
        const auto names = runtime.files();
        assert(std::find(names.begin(), names.end(), "Scripts/ping.luau") != names.end());
        assert(std::find(names.begin(), names.end(), "Data/large.bin") != names.end());
        assert(std::find(names.begin(), names.end(), "unused.bin") == names.end());
        assert(!std::filesystem::exists(runtime.root / "Data/large.bin"));
        const auto path = runtime.resolve("Data/large.bin");
        assert(std::filesystem::file_size(path) == 1024 * 1024 + 79);
        std::ifstream in(path, std::ios::binary);
        for (unsigned i = 0; i < 1024 * 1024 + 79; ++i) {
            assert(in.get() == int(i % 251));
        }
    }
    std::cout
        << "EXPORT_RUNTIME_OK native builder; selective dependency closure; multi-chunk demand file; exact contents; root-only VFS discovery\n";
    std::cout << "Validate separately: " << executable << " --validate-package\n";
}
