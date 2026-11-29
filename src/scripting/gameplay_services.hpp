#pragma once
#include "core/components.hpp"
#include "physics/queries.hpp"
#include <functional>
#include <string>
#include <vector>

// Native service adapters keep the VM/checker independent of Jolt, renderer and
// world-transition ownership. Callbacks run on the engine's main thread only.
struct ScriptServices {
    // device: 0 keyboard, 1 mouse, 2 gamepad. index=-1 resolves a name.
    std::function<bool(int, int, const std::string&, int)> inputButton;
    // kind: 0 position, 1 motion, 2 wheel, 3 left stick, 4 right stick.
    std::function<Vec3(int)> inputVector;
    std::function<float(int, const std::string&)> inputPadAxis;
    // 0 hide, 1 show, 2 visible, 3 locked.
    std::function<bool(int)> inputCursor;
    std::function<std::vector<RayHit>(Vec3,Vec3,float,float,unsigned,bool,Entity,int)> query;
    std::function<bool(Vec3,Vec3)> checkBox;
    std::function<std::vector<RayHit>(Entity, const Raycast&)> componentQuery;
    std::function<Entity(const std::string&,Vec3,Vec3)> spawnPrefab;
    std::function<Entity(Entity)> clone;
    std::function<bool(const std::string&,int)> levelRequest;
    std::function<std::string()> currentLevel;
    std::function<bool()> levelBusy;
    std::function<std::string(const std::string&,const std::string&)> saveGet;
    std::function<bool(const std::string&)> saveHas;
    std::function<void(const std::string&,const std::string*)> saveWrite;
};
struct ScriptContact {
    Entity receiver, other;
    int phase = 0; // 0 enter, 1 stay, 2 exit
    bool trigger = false;
};
