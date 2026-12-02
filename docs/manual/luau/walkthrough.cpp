#include "input/input.hpp"
#include "prefabs/prefab.hpp"
#include "project/project_io.hpp"
#include "project/tags.hpp"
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
    // Exercise the editor's real disk save/load path, including external settings.
    const auto projectPath = assets.root.parent_path() / "luau-project" / "Example.legacy";
    std::filesystem::create_directories(projectPath.parent_path());
    std::string error, diskSource, diskAssets;
    OrbitCamera diskCamera;
    World diskWorld;
    if (!ProjectIO::save(projectPath.string(), world, "", OrbitCamera{}, {}, error) ||
        !ProjectIO::load(
            projectPath.string(), diskWorld, diskSource, diskCamera, {}, error, &diskAssets)) {
        std::cerr << "Disk roundtrip failed: " << error << std::endl;
        return 1;
    }
    bool restored = false;
    diskWorld.each<LuauScript>([&](Entity, LuauScript& saved) {
        const auto ref = std::get<ScriptReference>(saved.fields.at("body"));
        restored = saved.path == "Example.luau" && saved.enabled &&
                   std::get<float>(saved.fields.at("speed")) == 5.f && ref.type == "RigidBody" &&
                   diskWorld.has<RigidBody>(ref.entity);
    });
    std::cout << "Disk script/path/overrides/reference restored=" << restored << std::endl;
    World prefabWorld;
    auto prefabRoot = prefabWorld.create(), originalChild = prefabWorld.create();
    prefabWorld.add(prefabRoot, Transform{});
    prefabWorld.add(originalChild, Transform{});
    setParent(prefabWorld, originalChild, prefabRoot);
    Prefabs::save(assets, "Manual.prefab", prefabWorld, prefabRoot, {});
    World scene;
    auto instance = Prefabs::spawn(assets, "Manual.prefab", scene, {}, {}, {});
    auto added = scene.create(), grandchild = scene.create();
    scene.add(added, Transform{});
    scene.add(grandchild, Transform{});
    scene.add(added, ObjectName{"ProjectOnly"});
    setParent(scene, added, instance);
    setParent(scene, grandchild, added);
    const auto templateBefore = readJsonFile(assets.resolve("Manual.prefab"), ProjectIO::maxBytes);
    bool prefabOkay = !scene.has<PrefabMember>(added) && !scene.has<PrefabMember>(grandchild);
    if (!ProjectIO::save(projectPath.string(), scene, "", {}, {}, error) ||
        !ProjectIO::load(projectPath.string(), diskWorld, diskSource, diskCamera, {}, error)) {
        std::cerr << error << std::endl;
        return 1;
    }
    Prefabs::validateLinks(assets, diskWorld, {});
    prefabOkay &=
        diskWorld.entities().size() == 4 &&
        readJsonFile(assets.resolve("Manual.prefab"), ProjectIO::maxBytes) == templateBefore;
    diskWorld.each<ObjectName>([&](Entity e, const ObjectName& name) {
        if (name.value == "ProjectOnly") {
            prefabOkay &= !diskWorld.has<PrefabMember>(e) &&
                          diskWorld.has<PrefabInstance>(getParent(diskWorld, e)) &&
                          Prefabs::tree(diskWorld, e).size() == 2;
        }
    });
    Prefabs::save(assets, "Manual.prefab", scene, instance, {});
    Prefabs::refresh(assets, "Manual.prefab", scene, {});
    auto savedTemplate = Prefabs::load(assets, "Manual.prefab", {});
    prefabOkay &= savedTemplate->entities().size() == 4;
    for (auto e : scene.entities()) {
        prefabOkay &= scene.has<PrefabMember>(e);
    }
    std::cout << "Project-only prefab children/structure/explicit save=" << prefabOkay << std::endl;
    // Caller deliberately precedes callee: lookup must work during onStart.
    std::ofstream(assets.root / "Caller.luau") << R"lua(
target = nil
local remote
function onStart()
    assert(target:getScript("missing") == nil)
    assert(target:getScript("myboy_iirwue") == nil)
    remote = target:getScript("MyBoy_iirwue")
    assert(remote ~= nil)
    assert(target:getScript("MyBoy_iirwue.luau") ~= nil)
    assert(remote.health == 100 and remote.privateValue == nil)
    remote.health = 80
    assert(remote:takeDamage(10) == 70)
    print("BRIDGE_OK")
end
function onUpdate(dt)
    if remote then print(remote.health) end
end
)lua";
    std::ofstream(assets.root / "MyBoy_iirwue.luau") << R"lua(
health = 100
local privateValue = 42
function takeDamage(amount)
    health = health - amount
    return health
end
)lua";
    World bridgeWorld;
    auto caller = bridgeWorld.create(), callee = bridgeWorld.create();
    bridgeWorld.add(caller, Transform{});
    bridgeWorld.add(callee, Transform{});
    LuauScript callerScript{"Caller.luau", true};
    callerScript.fields["target"] = ScriptReference{"GameObject", callee};
    bridgeWorld.add(caller, callerScript);
    bridgeWorld.add(callee, LuauScript{"MyBoy_iirwue.luau", true});
    bool bridgeOkay = false, staleOkay = false;
    LuauRuntime bridgeRuntime;
    bridgeRuntime.setLogger([&](const std::string& text) {
        std::cout << text << std::endl;
        bridgeOkay |= text.find("BRIDGE_OK") != std::string::npos;
        staleOkay |= text.find("no longer exists or is disabled") != std::string::npos;
    });
    bridgeRuntime.start(bridgeWorld, assets);
    bridgeWorld.destroy(callee);
    bridgeRuntime.update(.02f);
    bridgeRuntime.stop();
    std::cout << "Cross-object mixed-case lookup/calls/privacy/stale handle="
              << (bridgeOkay && staleOkay) << std::endl;
    std::ofstream(assets.root / "TimerExample.luau") << R"lua(
local timer
local resumed = false
local timeouts = 0
function onStart()
    timer = self:addComponent(Timer)
    timer.duration = 0.1
    timer.loop = true
    timer:start()
    timer:pause()
    assert(timer.running and timer.paused and timer.remaining > 0)
end
function onUpdate(dt)
    if not resumed then timer:resume() resumed = true end
end
function onTimerTimeout()
    timeouts = timeouts + 1
    if timeouts == 1 then
        timer:stop()
        assert(timer.elapsed == 0 and not timer.running)
        timer.loop = false
        timer:start()
    else
        assert(timeouts == 2 and not timer.running and timer.remaining == 0)
        print("TIMER_OK")
    end
end
)lua";
    World timerWorld;
    auto timerOwner = timerWorld.create();
    timerWorld.add(timerOwner, Transform{});
    timerWorld.add(timerOwner, LuauScript{"TimerExample.luau", true});
    bool timerOkay = false;
    LuauRuntime timerRuntime;
    timerRuntime.setLogger([&](const std::string& text) {
        std::cout << text << std::endl;
        timerOkay |= text.find("TIMER_OK") != std::string::npos;
    });
    timerRuntime.start(timerWorld, assets);
    timerRuntime.update(.2f);  // paused timer does not advance, then onUpdate resumes
    timerRuntime.update(.35f); // looping overrun coalesces to one timeout
    timerRuntime.update(.15f); // restarted one-shot completes
    if (!ProjectIO::save(projectPath.string(), timerWorld, "", {}, {}, error) ||
        !ProjectIO::load(projectPath.string(), diskWorld, diskSource, diskCamera, {}, error)) {
        std::cerr << error << std::endl;
        return 1;
    }
    bool timerRestored = false;
    diskWorld.each<Timer>([&](Entity, const Timer& t) {
        timerRestored = std::abs(t.duration - .1f) < .00001f && !t.loop && !t.running &&
                        t.elapsed == 0 && !t.initialized;
    });
    timerRuntime.stop();
    std::cout << "Timer script creation/control/events/disk settings="
              << (timerOkay && timerRestored) << std::endl;
    TagSettings::names = {"Untagged", "Player"};
    TagSettings tagSettings;
    tagSettings.save(assets);
    tagSettings.load(assets);
    std::ofstream(assets.root / "TagPrefab.luau") << R"lua(
prefabToSpawn = Prefab("Manual.prefab")
function onStart()
    assert(self.tag == "Untagged")
    self:setTag("Player")
    assert(self:getTag() == "Player" and self:compareTag("Player"))
    self.tag = "Untagged"
    self.tag = "Player"
    local instance = spawn(prefabToSpawn, Vector3(0, 0, 0), Vector3(0, 0, 0))
    assert(instance ~= nil)
    print("TAG_PREFAB_OK")
end
)lua";
    World tagWorld;
    auto tagOwner = tagWorld.create();
    tagWorld.add(tagOwner, Transform{});
    tagWorld.add(tagOwner, LuauScript{"TagPrefab.luau", true});
    bool tagOkay = false;
    LuauRuntime tagRuntime;
    tagRuntime.setLogger([&](const std::string& text) {
        std::cout << text << std::endl;
        tagOkay |= text.find("TAG_PREFAB_OK") != std::string::npos;
    });
    tagRuntime.start(tagWorld, assets);
    if (!ProjectIO::save(projectPath.string(), tagWorld, "", {}, {}, error) ||
        !ProjectIO::load(projectPath.string(), diskWorld, diskSource, diskCamera, {}, error)) {
        return 1;
    }
    bool tagRestored = false;
    diskWorld.each<ObjectTag>(
        [&](Entity, const ObjectTag& tag) { tagRestored |= tag.value == "Player"; });
    tagRuntime.stop();
    const auto prefabFields =
        LuauRuntime::inspectFields("prefabToSpawn = Prefab(\"Manual.prefab\")");
    const bool prefabFieldOkay = prefabFields.size() == 1 && prefabFields.count("prefabToSpawn");
    std::cout << "Tags scripting/registry/disk and prefab-field spawn="
              << (tagOkay && tagRestored && prefabFieldOkay) << std::endl;
    const std::string optionalSource = R"lua(
body = nil :: RigidBody?
target = nil :: (GameObject | nil)
clip = nil :: AnimationClip?
sound = nil :: AudioClip?
texture = nil :: Texture?
prefab = nil :: Prefab?
asset = nil :: Asset?
timer = nil :: Timer?
local private = nil :: RigidBody?
unknown = nil :: UnknownType?
notOptional = nil :: RigidBody
scalar = nil :: string?
assert(body == nil and clip == nil and sound == nil and texture == nil and prefab == nil)
function nested() nestedValue = nil :: AudioClip? end
function onStart()
    if body then
        assert(target ~= nil)
        assert(clip == "Walk.leanim" and sound == "Sound.wav" and texture == "Image.png")
        assert(prefab == "Thing.prefab" and asset == "Notes.txt" and timer == nil)
        print("OPTIONAL_ASSIGNED_OK")
    else
        assert(target == nil and clip == nil and sound == nil and texture == nil and prefab == nil and asset == nil)
        print("OPTIONAL_EMPTY_OK")
    end
end
)lua";
    std::ofstream(assets.root / "Optional.luau") << optionalSource;
    const auto optionalFields = LuauRuntime::inspectFields(optionalSource);
    const bool discoveredOptional =
        optionalFields.size() == 8 &&
        std::get<ScriptReference>(optionalFields.at("body")).type == "RigidBody" &&
        std::holds_alternative<std::string>(optionalFields.at("clip"));
    World optionalWorld;
    auto optionalOwner = optionalWorld.create(), optionalTarget = optionalWorld.create();
    optionalWorld.add(optionalOwner, Transform{});
    optionalWorld.add(optionalTarget, Transform{});
    optionalWorld.add(optionalTarget, RigidBody{});
    optionalWorld.add(optionalOwner, LuauScript{"Optional.luau", true});
    bool emptyOptional = false, assignedOptional = false;
    LuauRuntime optionalRuntime;
    optionalRuntime.setLogger([&](const std::string& text) {
        std::cout << text << std::endl;
        emptyOptional |= text.find("OPTIONAL_EMPTY_OK") != std::string::npos;
        assignedOptional |= text.find("OPTIONAL_ASSIGNED_OK") != std::string::npos;
    });
    optionalRuntime.start(optionalWorld, assets);
    optionalRuntime.stop();
    auto& optionalScript = optionalWorld.get<LuauScript>(optionalOwner);
    optionalScript.fields = optionalFields; // Explicit empty overrides also remain nil.
    optionalRuntime.start(optionalWorld, assets);
    optionalRuntime.stop();
    optionalScript.fields["body"] = ScriptReference{"RigidBody", optionalTarget};
    optionalScript.fields["target"] = ScriptReference{"GameObject", optionalTarget};
    optionalScript.fields["clip"] = std::string("Walk.leanim");
    optionalScript.fields["sound"] = std::string("Sound.wav");
    optionalScript.fields["texture"] = std::string("Image.png");
    optionalScript.fields["prefab"] = std::string("Thing.prefab");
    optionalScript.fields["asset"] = std::string("Notes.txt");
    if (!ProjectIO::save(projectPath.string(), optionalWorld, "", {}, {}, error) ||
        !ProjectIO::load(projectPath.string(), diskWorld, diskSource, diskCamera, {}, error)) {
        return 1;
    }
    optionalRuntime.start(diskWorld, assets);
    optionalRuntime.stop();
    std::cout << "Optional typed fields/discovery/nil/overrides/disk="
              << (discoveredOptional && emptyOptional && assignedOptional) << std::endl;
    SDL_Quit();
    return restored && prefabOkay && bridgeOkay && staleOkay && timerOkay && timerRestored &&
                   tagOkay && tagRestored && prefabFieldOkay && discoveredOptional &&
                   emptyOptional && assignedOptional
               ? 0
               : 1;
}
