#include "scripting/luau_compat.hpp"
#include "scripting/luau_vm.hpp"
namespace {
int levelCall(lua_State* L) {
    auto* vm = static_cast<LuauVM*>(legacyLuaOwner(L));
    auto* services = vm->services();
    const int op = int(lua_tointeger(L, lua_upvalueindex(1)));
    if (op == 4) {
        if (services && services->currentLevel) {
            const auto name = services->currentLevel();
            if (!name.empty()) {
                lua_pushlstring(L, name.data(), name.size());
                return 1;
            }
        }
        lua_pushnil(L);
        return 1;
    }
    if (!services || !services->levelRequest) {
        lua_pushboolean(L, false);
        lua_pushliteral(L, "Level service unavailable");
        return 2;
    }
    std::size_t length = 0;
    const char* raw =
        (op == 0 || op == 1 || op == 2 || op == 5) ? luaL_optlstring(L, 1, "", &length) : "";
    if (length > 128 ||
        std::string_view(raw, length).find_first_of("/\\:\0", 0, 4) != std::string_view::npos) {
        return luaL_error(L, "Invalid level name");
    }
    std::string name(raw, length);
    if (op == 3 && services->currentLevel) {
        name = services->currentLevel();
    }
    const int action = op == 2 ? 3 : op == 6 ? 1 : op == 7 ? 2 : 0;
    bool accepted = false;
    try {
        accepted = services->levelRequest(name, action);
    } catch (const std::exception& e) {
        lua_pushboolean(L, false);
        lua_pushstring(L, e.what());
        return 2;
    }
    lua_pushboolean(L, accepted);
    if (accepted) {
        lua_pushnil(L);
    } else {
        lua_pushliteral(L, "Level request rejected (unknown level, busy transition or boundary)");
    }
    return 2;
}
} // namespace
void LuauVM::installLevels() {
    const char* names[]{"loadLevel",
                        "loadLevelAsync",
                        "unloadLevel",
                        "restartLevel",
                        "getCurrentLevel",
                        "setCurrentLevel",
                        "nextLevel",
                        "previousLevel"};
    for (int i = 0; i < 8; ++i) {
        lua_pushinteger(state_, i);
        lua_pushcclosure(state_, levelCall, 1);
        lua_setglobal(state_, names[i]);
    }
}
