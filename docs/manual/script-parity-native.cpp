#include "prefabs/prefab.hpp"
#include "project/project_io.hpp"
#include "scripting/luau_runtime.hpp"
#include <iostream>
int main() {
    AssetManager assets;
    assets.root = std::filesystem::current_path() / ".cache/parity-assets";
    std::filesystem::create_directories(assets.root);
    const std::string source = R"(
body = self:getComponent(RigidBody)
target = nil
function onStart()
    print(body ~= nil and "Inspector body resolved" or "body missing")
    print(target ~= nil and "Inspector object resolved" or "target missing")
    if body then body:setVelocity(Vector3(1,2,3)) end
    print(randomInt(7,7) == 7 and "random callable" or "random unavailable")
    print(isKeyDown(-1) and "unexpected key" or "unbound input neutral")
end
function onLevelLoaded(name) print("loaded: " .. name) end
function onLevelFailedToLoad(name, err) print("failed: " .. name .. ": " .. err) end
)";
    std::ofstream(assets.root / "Example.luau") << source;
    auto fields = LuauRuntime::inspectFields(source);
    std::cout << "Discovered fields: " << fields.size() << "\n";
    World world;
    auto owner = world.create(), target = world.create();
    world.add(owner, Transform{});
    world.add(target, Transform{});
    world.add(target, RigidBody{});
    LuauScript attachment;
    attachment.path = "Example.luau";
    attachment.fields["body"] = ScriptReference{"RigidBody", target};
    attachment.fields["target"] = ScriptReference{"GameObject", target};
    world.add(owner, attachment);
    LuauRuntime runtime;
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
    decoded.world.each<LuauScript>([&](Entity, const LuauScript& script) {
        const auto ref = std::get<ScriptReference>(script.fields.at("body"));
        std::cout << "Reloaded reference: " << ref.type
                  << ", live=" << decoded.world.alive(ref.entity) << "\n";
    });
}
