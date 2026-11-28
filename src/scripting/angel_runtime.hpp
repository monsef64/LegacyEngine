#pragma once
#include "assets/assets.hpp"
#include "core/components.hpp"
#include <functional>
#include <memory>
#include <string>

// Each attachment owns an isolated module; no Lua runtime or implicit eval API.
class AngelRuntime {
  public:
    AngelRuntime();
    ~AngelRuntime();
    AngelRuntime(const AngelRuntime&) = delete;
    AngelRuntime& operator=(const AngelRuntime&) = delete;
    void start(World& world, const AssetManager& assets);
    void update(float dt);
    void fixedUpdate(float dt);
    void stop();
    void setInputQuery(std::function<bool(const std::string&, int)> query);
    void setLogger(std::function<void(const std::string&)> logger);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
