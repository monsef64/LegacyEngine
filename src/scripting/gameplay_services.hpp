#pragma once
#include "core/components.hpp"
#include "physics/queries.hpp"
#include <functional>
#include <string>
#include <vector>

// Native service adapters keep the VM/checker independent of Jolt, renderer and
// world-transition ownership. Callbacks run on the engine's main thread only.
struct ScriptServices {
    std::function<std::vector<RayHit>(Vec3,Vec3,float,float,unsigned,bool,Entity,int)> query;
    std::function<bool(Vec3,Vec3)> checkBox;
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
