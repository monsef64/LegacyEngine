#include "prefabs/prefab.hpp"
#include "project/project_io.hpp"
#include "scripting/luau_runtime.hpp"
#include <iostream>
// Manual console walkthrough only; not a test target.
int main() {
    World world;
    auto e = world.create();
    world.add(e, Transform{});
    world.add(e, ObjectName{"Probe"});
    world.add(e, AudioSource{});
    LuauScript script{"Gameplay.luau", true};
    script.fields["speed"] = 9.0f;
    world.add(e, script);
    AssetManager assets;
    assets.root = "docs/manual/gameplay-vm";
    auto encoded = ProjectIO::encode(world, "", OrbitCamera{}, ProjectIO::Meshes{});
    ProjectIO::Loaded loaded;
    ProjectIO::decode(encoded, loaded, ProjectIO::Meshes{});
    std::cout << "roundtrip="
              << std::get<float>(
                     loaded.world.get<LuauScript>(loaded.world.entities()[0]).fields.at("speed"))
              << "\n";
    auto declarations = LuauRuntime::inspectFields(
        "global number speed = 2\nglobal int n\nglobal bool toggle\nglobal string label\nglobal Vector3 v\n");
    std::cout << "declarations=" << declarations.size() << "\n";
    auto receiver = world.create();
    world.add(receiver, Transform{});
    world.add(receiver, ObjectName{"Receiver"});
    world.add(receiver, LuauScript{"Receiver.luau", true});
    LuauRuntime runtime;
    runtime.setLogger([](const std::string& s) { std::cout << s << "\n"; });
    ScriptServices services;
    services.query = [e](Vec3 origin, Vec3, float, float, unsigned, bool, Entity, int) {
        if (origin.x == 1) {
            return std::vector<RayHit>{};
        }
        return std::vector<RayHit>{{e, {1, 2, 3}, {0, 1, 0}, 5}};
    };
    services.clone = [&](Entity source) { return Prefabs::clone(world, source, world); };
    std::map<std::string, std::string> save;
    services.saveWrite = [&](const std::string& key, const std::string* v) {
        if (v) {
            save[key] = *v;
        } else {
            save.erase(key);
        }
    };
    services.saveGet = [&](const std::string& key, const std::string& fallback) {
        return save.count(key) ? save[key] : fallback;
    };
    runtime.setServices(services);
    runtime.start(world, assets);
    world.get<AudioSource>(e).play();
    for (int i = 0; i < 5; ++i) {
        runtime.update(.016f);
    }
    runtime.postPhysics({{e, e, 0, false}, {e, e, 2, true}});
    runtime.postMouse(e, true, false);
    runtime.postMouse({}, false, false);
    std::cout << "objects=" << world.entities().size() << "\n";
    runtime.stop();
}
