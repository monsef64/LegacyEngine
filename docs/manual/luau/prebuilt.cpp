// Manual compiler/VM link walkthrough; not an automated test target.
#include "scripting/luau_compat.hpp"
#include <iostream>
int main() {
    auto* state = luaL_newstate();
    luaL_openlibs(state);
    const std::string source = "local value: number = 6 * 7; print(`Prebuilt Luau: {value}`)";
    const auto bytecode = Luau::compile(source);
    int result = luau_load(state, "prebuilt", bytecode.data(), bytecode.size(), 0);
    if (!result) result = lua_pcall(state, 0, 0, 0);
    if (result) std::cerr << lua_tostring(state, -1) << '\n';
    lua_close(state);
    return result ? 1 : 0;
}
