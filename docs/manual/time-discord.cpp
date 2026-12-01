// Manual native walkthrough, not a CMake/CTest target. Usage: file.luau [--rpc]
#include "scripting/luau_discord.hpp"
#include "scripting/luau_runtime.hpp"
#include "scripting/luau_vm.hpp"
#include <SDL3/SDL.h>
#include <iostream>
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: time-discord file.luau [--rpc]\n";
        return 1;
    }
    SDL_Init(0);
    AssetManager assets;
    assets.root = std::filesystem::current_path() / ".cache/time-discord/Assets";
    std::filesystem::create_directories(assets.root);
    const auto file = assets.root / "Walkthrough.luau";
    std::filesystem::copy_file(argv[1], file, std::filesystem::copy_options::overwrite_existing);
    DiscordSettings settings;
    settings.enabled = argc > 2 && std::string(argv[2]) == "--rpc";
    settings.save(assets);
    World world;
    const auto owner = world.create();
    world.add(owner, Transform{});
    world.add(owner, LuauScript{"Walkthrough.luau", true});
    bool success = false, failed = false;
    LuauRuntime runtime;
    runtime.setLogger([&](const std::string& message) {
        std::cout << message << std::endl;
        success |= message.find("SCRIPT_OK") != std::string::npos;
        failed |= message.find("assertion failed") != std::string::npos;
    });
    runtime.start(world, assets);
    for (int frame = 0; frame < 180; ++frame) {
        runtime.update(.01f);
        SDL_Delay(10);
    }
    std::cout << "Discord status before stop: " << DiscordPresence::service.status() << std::endl;
    runtime.stop();
    std::cout << "Discord status after stop: " << DiscordPresence::service.status() << std::endl;
    if (!settings.enabled) {
        const char* invalid[]{"Time.getUnixTimeFromDateTime({year=1900,month=2,day=29})",
                              "Time.getDateTimeDictFromUnixTime(253402300800)",
                              "Time.getDateTimeDictFromDateTimeString('2024-02-29T12:34:56+01:00')",
                              "Time.getOffsetStringFromOffsetMinutes(1.5)",
                              "Time.MONTH_JANUARY=99",
                              "DiscordRPC.appId=1099618430065324082",
                              "DiscordRPC.startTimestamp=-1"};
        int rejected = 0;
        for (const auto* source : invalid) {
            LuauVM vm;
            rejected += !vm.execute(source, "expected-invalid", false);
        }
        std::cout << "Manually rejected invalid inputs=" << rejected << "/7\n";
        failed |= rejected != 7;
    }
    SDL_Quit();
    return success && !failed ? 0 : 1;
}
