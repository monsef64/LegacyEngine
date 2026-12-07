#pragma once
#include "assets/assets.hpp"
#include "scripting/gameplay_services.hpp"
#include <array>
#include <memory>
class LuauRuntime {
  public:
    struct Diagnostic {
        int row = 1, column = 1, severity = 0;
        std::string message;
    };
    LuauRuntime();
    ~LuauRuntime();
    LuauRuntime(const LuauRuntime&) = delete;
    LuauRuntime& operator=(const LuauRuntime&) = delete;
    static std::vector<Diagnostic> checkSource(const std::string& source);
    static std::vector<Diagnostic> checkSourceOnWorker(const std::string& source) {
        return checkSource(source);
    }
    static std::map<std::string, ScriptField> inspectFields(const std::string& source);
    void start(World& world, const AssetManager& assets);
    void update(float dt);
    void fixedUpdate(float dt);
    void stop();
    void postPhysics(const std::vector<ScriptContact>& contacts);
    void postMouse(Entity hovered, bool pressed, bool released);
    void postLevel(const std::string& name, const std::string& error = {}, bool failed = false);
    void setServices(ScriptServices services);
    void setMeshes(const std::array<MeshHandle, 6>& meshes);
    void setEditorMode(bool editor);
    void setMouseLock(std::function<bool(bool)> callback);
    void setInputQuery(std::function<bool(const std::string&, int)> callback);
    void setLogger(std::function<void(const std::string&)> callback);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
