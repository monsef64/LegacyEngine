#pragma once
// LuaJIT uses the Lua 5.1 API; adapt the small 5.2/5.4 surface used by bindings.
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <luajit.h>
#include <lualib.h>
}
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#define lua_rawlen lua_objlen
inline int lua_absindex(lua_State* L, int index) {
    return index > 0 || index <= LUA_REGISTRYINDEX ? index : lua_gettop(L) + index + 1;
}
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
inline void legacyLuaUservalues(lua_State* L) {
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
    legacyLuaUservalues(L);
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
    legacyLuaUservalues(L);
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
inline void luaL_requiref(lua_State* L, const char* name, lua_CFunction open, int global) {
    lua_pushcfunction(L, open);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (global) {
        lua_pushvalue(L, -1);
        lua_setglobal(L, name);
    }
}
inline const char* luaL_tolstring(lua_State* L, int index, std::size_t* length) {
    index = lua_absindex(L, index);
    if (luaL_callmeta(L, index, "__tostring")) {
        if (!lua_isstring(L, -1)) {
            luaL_error(L, "__tostring must return a string");
        }
    } else {
        switch (lua_type(L, index)) {
        case LUA_TSTRING:
        case LUA_TNUMBER:
            lua_pushvalue(L, index);
            break;
        case LUA_TBOOLEAN:
            lua_pushstring(L, lua_toboolean(L, index) ? "true" : "false");
            break;
        case LUA_TNIL:
            lua_pushliteral(L, "nil");
            break;
        default:
            lua_pushfstring(
                L, "%s: %p", lua_typename(L, lua_type(L, index)), lua_topointer(L, index));
            break;
        }
    }
    return lua_tolstring(L, -1, length);
}
inline void legacyLuaSetOwner(lua_State* L, void* owner) {
    lua_pushlightuserdata(L, owner);
    lua_setfield(L, LUA_REGISTRYINDEX, "LegacyOwner");
}
inline void* legacyLuaOwner(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "LegacyOwner");
    void* owner = lua_touserdata(L, -1);
    lua_pop(L, 1);
    return owner;
}
inline int legacyLuaResume(lua_State* L, int arguments) {
    return lua_resume(L, arguments);
}
// Replace a table with a protected read-only proxy. The backing table stays
// reachable only through __index; rawset is not exposed to gameplay scripts.
inline void legacyLuaReadonly(lua_State* L, int index) {
    index = lua_absindex(L, index);
    lua_newtable(L);
    lua_newtable(L);
    lua_pushvalue(L, index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, [](lua_State* state) -> int {
        return luaL_error(state, "Attempt to modify a read-only table");
    });
    lua_setfield(L, -2, "__newindex");
    lua_pushboolean(L, 0);
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_replace(L, index);
}
inline void legacyLuaPushInteger(lua_State* L, std::int64_t value) {
    lua_pushnumber(L, double(value));
}
#define lua_pushinteger legacyLuaPushInteger
