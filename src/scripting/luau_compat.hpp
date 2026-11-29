#pragma once
// Native Luau VM/compiler, not LuaJIT and not a Lua source evaluator exposed to scripts.
#include <Luau/Compiler.h>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <lua.h>
#include <lualib.h>
#include <string>
#define lua_rawlen lua_objlen
#undef lua_pushcfunction
#undef lua_pushcclosure
inline void lua_pushcfunction(lua_State* L, lua_CFunction f) {
    lua_pushcclosurek(L, f, "native", 0, nullptr);
}
inline void lua_pushcclosure(lua_State* L, lua_CFunction f, int n) {
    lua_pushcclosurek(L, f, "native", n, nullptr);
}
#undef luaL_error
inline int legacyLuauError(lua_State* L, const char* format, ...) {
    char text[4096];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    luaL_errorL(L, "%s", text);
}
#define luaL_error legacyLuauError
inline bool legacyLuaIntegerInRange(lua_Number n) {
    return std::isfinite(n) && std::floor(n) == n && n >= -9007199254740991.0 &&
           n <= 9007199254740991.0;
}
inline int lua_isinteger(lua_State* L, int index) {
    return lua_type(L, index) == LUA_TNUMBER && legacyLuaIntegerInRange(lua_tonumber(L, index));
}
inline std::int64_t legacyLuaCheckInteger(lua_State* L, int index) {
    auto n = luaL_checknumber(L, index);
    if (!legacyLuaIntegerInRange(n)) {
        luaL_argerror(L, index, "exact finite integer required");
    }
    return std::int64_t(n);
}
inline std::int64_t legacyLuaOptInteger(lua_State* L, int index, lua_Integer fallback) {
    return lua_isnoneornil(L, index) ? fallback : legacyLuaCheckInteger(L, index);
}
#define luaL_checkinteger legacyLuaCheckInteger
#define luaL_optinteger legacyLuaOptInteger
inline void lua_pushglobaltable(lua_State* L) {
    lua_pushvalue(L, LUA_GLOBALSINDEX);
}
inline void* lua_newuserdatauv(lua_State* L, std::size_t size, int) {
    return lua_newuserdata(L, size);
}
inline void legacyLuauUservalues(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "LegacyUservalues");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_newtable(L);
        lua_pushliteral(L, "k");
        lua_setfield(L, -2, "__mode");
        lua_setmetatable(L, -2);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, "LegacyUservalues");
    }
}
inline int lua_getiuservalue(lua_State* L, int index, int slot) {
    index = lua_absindex(L, index);
    if (slot != 1) {
        lua_pushnil(L);
        return LUA_TNIL;
    }
    legacyLuauUservalues(L);
    lua_pushvalue(L, index);
    lua_rawget(L, -2);
    lua_remove(L, -2);
    return lua_type(L, -1);
}
inline int lua_setiuservalue(lua_State* L, int index, int slot) {
    index = lua_absindex(L, index);
    const int value = lua_gettop(L);
    if (slot != 1) {
        lua_pop(L, 1);
        return 0;
    }
    legacyLuauUservalues(L);
    lua_pushvalue(L, index);
    lua_pushvalue(L, value);
    lua_rawset(L, -3);
    lua_pop(L, 2);
    return 1;
}
inline int lua_geti(lua_State* L, int index, lua_Integer key) {
    index = lua_absindex(L, index);
    lua_pushinteger(L, key);
    lua_gettable(L, index);
    return lua_type(L, -1);
}
inline lua_Integer luaL_len(lua_State* L, int index) {
    return lua_objlen(L, index);
}
inline void luaL_setmetatable(lua_State* L, const char* name) {
    luaL_getmetatable(L, name);
    lua_setmetatable(L, -2);
}
inline void* luaL_testudata(lua_State* L, int index, const char* name) {
    auto* p = lua_touserdata(L, index);
    if (!p || !lua_getmetatable(L, index)) {
        return nullptr;
    }
    luaL_getmetatable(L, name);
    bool match = lua_rawequal(L, -1, -2);
    lua_pop(L, 2);
    return match ? p : nullptr;
}
inline void luaL_requiref(lua_State* L, const char* name, lua_CFunction open, int global) {
    lua_pushcfunction(L, open);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (global) {
        lua_pushvalue(L, -1);
        lua_setglobal(L, name);
    }
}
inline int luaL_ref(lua_State* L, int table) {
    if (table != LUA_REGISTRYINDEX) {
        return luaL_error(L, "Registry references only");
    }
    int r = lua_ref(L, -1);
    lua_pop(L, 1);
    return r;
}
inline void luaL_unref(lua_State* L, int, int ref) {
    if (ref >= 0) {
        lua_unref(L, ref);
    }
}
inline int
luaL_loadbufferx(lua_State* L, const char* data, std::size_t size, const char* name, const char*) {
    Luau::CompileOptions options;
    options.optimizationLevel = 1;
    options.debugLevel = 1;
    const auto bytecode = Luau::compile(std::string(data, size), options);
    return luau_load(L, name, bytecode.data(), bytecode.size(), 0);
}
inline void legacyLuaSetOwner(lua_State* L, void* owner) {
    lua_callbacks(L)->userdata = owner;
}
inline void* legacyLuaOwner(lua_State* L) {
    return lua_callbacks(L)->userdata;
}
inline int legacyLuaResume(lua_State* L, int arguments) {
    return lua_resume(L, nullptr, arguments);
}

inline void legacyLuauPushInteger(lua_State* L, std::int64_t value) {
    lua_pushnumber(L, double(value));
}
#define lua_pushinteger legacyLuauPushInteger
