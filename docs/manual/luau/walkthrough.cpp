#include "input/input.hpp"
#include "project/project_io.hpp"
#include "scripting/luau_runtime.hpp"
#include <iostream>
int main() {
    SDL_Init(0);
    AssetManager assets;
    assets.root = std::filesystem::current_path() / ".cache/luau-assets";
    std::filesystem::create_directories(assets.root);
    std::string source = R"lua(
speed = 3
body = self:getComponent(RigidBody)
local private = 12
local text = [[
notAField = 99
]]
function unrelated()
    notTopLevel = 7
end
function onStart()
    local message: string = `Luau start speed={speed}`
    print(message)
    print(body ~= nil and "Inspector body resolved" or "body missing")
    if body then body:setVelocity(Vector3(1,2,3)) end
    on("hello",function(a,b) print(`payload {a} {b}`) end)
    emit("hello", 42, "world")
    task(function() waitForSeconds(0.01) print("task resumed") end)
end
function onUpdate(dt)
    if not reported then
        reported=true
        print(self:getName())
        print(type(getMouseDelta()))
    end
end
function onLevelLoaded(name) print(`loaded {name}`) end
function onDestroy() print("destroyed") end
)lua";
    std::ofstream(assets.root / "Example.luau") << source;
    const auto declarations = LuauRuntime::inspectFields(source);
    std::cout << "Discovered fields: " << declarations.size() << std::endl;
    World world;
    auto owner = world.create(), target = world.create();
    world.add(owner, Transform{});
    world.add(owner, ObjectName{"Owner"});
    world.add(target, Transform{});
    world.add(target, RigidBody{});
    LuauScript script;
    script.path = "Example.luau";
    script.fields["body"] = ScriptReference{"RigidBody", target};
    script.fields["speed"] = 5.f;
    world.add(owner, script);
    InputState input;
    LuauRuntime runtime;
    runtime.setLogger([](const std::string& text) { std::cout << text << std::endl; });
    runtime.start(world, assets);
    runtime.postLevel("Example");
    runtime.update(.02f);
    runtime.update(.02f);
    runtime.fixedUpdate(1.f / 60);
    runtime.stop();
    std::cout << "Velocity x=" << world.get<RigidBody>(target).linearVelocity.x << std::endl;
    auto encoded = ProjectIO::encode(world, "", OrbitCamera{}, ProjectIO::Meshes{});
    ProjectIO::Loaded loaded;
    ProjectIO::decode(encoded, loaded, ProjectIO::Meshes{});
    std::cout << "Serialized objects=" << loaded.world.entities().size() << std::endl;
    SDL_Quit();
}
