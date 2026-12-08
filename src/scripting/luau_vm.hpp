#pragma once
#include "scripting/gameplay_services.hpp"
#include "scripting/luau_fields.hpp"
#include "scripting/native_storage.hpp"

#include "core/components.hpp"
#include "core/ecs.hpp"
#include <chrono>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
class LuauScene;

struct lua_State;
struct lua_Debug;

// Persistent, restricted Lua state and bounded console transcript; no UI dependency.
class LuauVM {
  public:
    enum class Kind { Info, Output, Error, Warning };
    struct Line {
        Kind kind;
        ScriptText text;
    };
    static constexpr std::size_t maxSourceBytes = 64 * 1024;
    static constexpr std::size_t maxLines = 1000;
    static constexpr std::size_t maxLineBytes = 8192;
    static constexpr std::size_t memoryLimit = SIZE_MAX; // accounting/representation only

    LuauVM();
    ~LuauVM();
    LuauVM(const LuauVM&) = delete;
    LuauVM& operator=(const LuauVM&) = delete;
    bool execute(std::string_view source,
                 std::string_view sourceName = "editor",
                 bool startScene = true);
    void startRuntime();
    void setServices(ScriptServices* services) {
        services_ = services;
    }
    ScriptServices* services() const {
        return services_;
    }
    void reset();
    void setAssetRoot(const std::filesystem::path& root);
    void bindWorld(World& world,
                   MeshHandle cube = {},
                   MeshHandle sphere = {},
                   MeshHandle capsule = {},
                   MeshHandle cone = {},
                   MeshHandle plane = {});
    bool bindObject(Entity entity);
    bool bindScriptTypes(const std::vector<std::string>& names);
    bool bindExports(const std::vector<LegacyExportField>& fields);
    void nameScript(Entity entity, const std::string& path);
    static int pushNamedScript(lua_State* caller, World& world, Entity entity, const char* name);
    void update(float deltaTime, double waitDelta = -1);
    void
    objectEvent(Entity entity, const char* name, Entity other = {}, bool colliderArgument = false);
    void message(std::string_view text) {
        append(Kind::Info, text);
    }
    void fixedUpdate(float deltaTime);
    void shutdown();
    struct Resolution {
        int width, height;
        float refreshRate;
    };
    using EventValue = std::variant<std::monostate, bool, double, std::string, Resolution>;
    using StoredEventValue = std::variant<std::monostate, bool, double, ScriptText, Resolution>;
    static bool hasTasks();
    static bool postEvent(std::string name, std::vector<EventValue> values = {});
    static void dispatchEvents();
    static void clearEvents();
    void clear() {
        lines_.clear();
    }
    const ScriptDeque<Line>& lines() const {
        return lines_;
    }
    bool ready() const {
        return state_ != nullptr;
    }

  private:
    struct NamedProxy {
        World* world;
        Entity entity;
        char name[256];
    };
    static ScriptArray<LuauVM*> namedScripts_;
    inline static unsigned namedCalls_ = 0;
    Entity scriptEntity_;
    std::string scriptPath_, scriptName_;
    int budgetDepth_ = 0;
    static LuauVM* resolveNamed(const NamedProxy& proxy);
    static int namedIndex(lua_State* L);
    static int namedWrite(lua_State* L);
    static int namedInvoke(lua_State* L);
    static int namedTransfer(
        lua_State* L, int operation, const NamedProxy& proxy, const char* member, int first);
    ScriptServices* services_ = nullptr;
    lua_State* state_ = nullptr;
    World* world_ = nullptr;
    std::filesystem::path assetRoot_;
    MeshHandle meshes_[5];
    std::unique_ptr<LuauScene> scene_;
    void installScene();
    void installInput();
    void installLevels();
    void installEvents();
    void removeEventListeners();
    void receiveEvent(const ScriptText& name, const ScriptArray<StoredEventValue>& values);
    static int eventAPI(lua_State* state);
    struct Listener {
        ScriptText name;
        int token, reference;
    };
    ScriptArray<Listener> listeners_;
    int nextListener_ = 1;
    void beginBudget();
    void endBudget();
    std::size_t allocated_ = 0, errorCount_ = 0;
    int remainingInstructions_ = 0;
    std::chrono::steady_clock::time_point deadline_;
    ScriptDeque<Line> lines_;
    void append(Kind kind, std::string_view text);
    static void* allocate(void* user, void* pointer, std::size_t oldSize, std::size_t newSize);
    static int print(lua_State* state);
    static int log(lua_State* state);
    static int traceback(lua_State* state);
    static void instructionHook(lua_State* state, lua_Debug* debug);
};
