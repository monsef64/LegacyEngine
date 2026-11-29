#include "prefabs/prefab.hpp"
#include "project/project_io.hpp"
#include "scripting/angel_runtime.hpp"
#include <iostream>
int main() {
    AssetManager assets;
    assets.root = std::filesystem::current_path() / ".cache/parity-assets";
    std::filesystem::create_directories(assets.root);
    const std::string source = R"(
RigidBody@ body;
GameObject@ target;
void Awake() {
    print(body !is null && body.isValid() ? "Inspector body resolved" : "body missing");
    print(target !is null && target.isAlive() ? "Inspector object resolved" : "target missing");
    if(body !is null) body.setVelocity(Vector3(1,2,3));
    print(Random::randomInt(7,7)==7 ? "random callable" : "random unavailable");
    print(Input::isKeyDown(-1) ? "unexpected key" : "unbound input neutral");
}
void LevelLoaded(string name) { print("loaded: "+name); }
void LevelFailedToLoad(string name,string error) { print("failed: "+name+": "+error); }
)";
    std::ofstream(assets.root / "Example.as") << source;
    auto fields = AngelRuntime::inspectFields(source);
    std::cout << "Discovered fields: " << fields.size() << "\n";
    World world;
    auto owner = world.create(), target = world.create();
    world.add(owner, Transform{});
    world.add(target, Transform{});
    world.add(target, RigidBody{});
    AngelScript attachment;
    attachment.path = "Example.as";
    attachment.fields["body"] = ScriptReference{"RigidBody", target};
    attachment.fields["target"] = ScriptReference{"GameObject", target};
    world.add(owner, attachment);
    AngelRuntime runtime;
    runtime.setLogger([](const std::string& message) { std::cout << message << "\n"; });
    runtime.start(world, assets);
    runtime.postLevel("Example");
    runtime.postLevel("Missing", "not found", true);
    runtime.stop();
    std::cout << "Native velocity x: " << world.get<RigidBody>(target).linearVelocity.x << "\n";
    ProjectIO::Meshes meshes{};
    auto text = ProjectIO::encode(world, "", OrbitCamera{}, meshes);
    ProjectIO::Loaded decoded;
    ProjectIO::decode(text, decoded, meshes);
    decoded.world.each<AngelScript>([&](Entity, const AngelScript& script) {
        const auto ref = std::get<ScriptReference>(script.fields.at("body"));
        std::cout << "Reloaded reference: " << ref.type
                  << ", live=" << decoded.world.alive(ref.entity) << "\n";
    });
}
