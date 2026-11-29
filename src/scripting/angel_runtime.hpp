#pragma once
#include "assets/assets.hpp"
#include "core/components.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "scripting/gameplay_services.hpp"

// Each attachment owns an isolated module; no Lua runtime or implicit eval API.
class AngelRuntime {
  public:
    AngelRuntime();
    ~AngelRuntime();
    AngelRuntime(const AngelRuntime&) = delete;
    AngelRuntime& operator=(const AngelRuntime&) = delete;
    struct Diagnostic {
        int row = 1, column = 1;
        int severity = 0; // 0 error, 1 warning, 2 information
        std::string message;
    };
    // Compile-only: does not initialize globals or execute project source.
    static std::vector<Diagnostic> checkSource(const std::string& source);
    // Only for a short-lived worker thread, while a main-thread runtime exists.
    static std::vector<Diagnostic> checkSourceOnWorker(const std::string& source);
    static std::map<std::string,ScriptField> inspectFields(const std::string& source);
    void start(World& world, const AssetManager& assets);
    void update(float dt);
    void setServices(ScriptServices services);
    void postPhysics(const std::vector<ScriptContact>& contacts);
    void postMouse(Entity hovered, bool pressed, bool released);
    void postLevel(const std::string& name, const std::string& error = {}, bool failed = false);
    void fixedUpdate(float dt);
    void stop();
    void setMouseLock(std::function<bool(bool)> callback);
    void setInputQuery(std::function<bool(const std::string&, int)> query);
    void setLogger(std::function<void(const std::string&)> logger);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
