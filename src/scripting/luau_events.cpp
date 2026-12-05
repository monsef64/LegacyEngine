#include "scripting/luau_compat.hpp"
#include "scripting/luau_scene.hpp"
#include "scripting/luau_vm.hpp"
#include <algorithm>
namespace {
struct Event {
    ScriptText name;
    ScriptArray<LuauVM::StoredEventValue> values;
};
ScriptDeque<Event> queue;
ScriptArray<LuauVM*> subscribers;
constexpr std::size_t maxQueued = 256, maxListeners = 128, maxArguments = 8;
void pushValue(lua_State* L, const LuauVM::StoredEventValue& value) {
    if (auto* v = std::get_if<bool>(&value)) {
        lua_pushboolean(L, *v);
    } else if (auto* v = std::get_if<double>(&value)) {
        lua_pushnumber(L, *v);
    } else if (auto* v = std::get_if<ScriptText>(&value)) {
        lua_pushlstring(L, v->data(), v->size());
    } else if (auto* r = std::get_if<LuauVM::Resolution>(&value)) {
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, r->width);
        lua_setfield(L, -2, "width");
        lua_pushinteger(L, r->height);
        lua_setfield(L, -2, "height");
        lua_pushnumber(L, r->refreshRate);
        lua_setfield(L, -2, "refreshRate");
    } else {
        lua_pushnil(L);
    }
}
} // namespace
bool LuauVM::postEvent(std::string name, std::vector<EventValue> values) {
    if (name.empty() || name.size() > 128 || values.size() > maxArguments ||
        queue.size() >= maxQueued) {
        return false;
    }
    for (const auto& value : values) {
        if (auto* s = std::get_if<std::string>(&value); s && s->size() > 4096) {
            return false;
        }
    }
    try {
        ScriptArray<StoredEventValue> stored;
        stored.reserve(values.size());
        for (const auto& value : values) {
            std::visit(
                [&](const auto& item) {
                    using T = std::decay_t<decltype(item)>;
                    if constexpr (std::is_same_v<T, std::string>) {
                        stored.emplace_back(ScriptText(item.data(), item.size()));
                    } else {
                        stored.emplace_back(item);
                    }
                },
                value);
        }
        queue.push_back({ScriptText(name.data(), name.size()), std::move(stored)});
        return true;
    } catch (const std::bad_alloc&) {
        return false; // Public producer API reports queue/admission failure.
    }
}
void LuauVM::clearEvents() {
    queue.clear();
}
void LuauVM::dispatchEvents() {
    namedCalls_ = 0;
    // New events wait until the next pump; recursive emits cannot monopolize a frame.
    const auto count = queue.size();
    for (std::size_t i = 0; i < count && !queue.empty(); ++i) {
        auto event = std::move(queue.front());
        queue.pop_front();
        const auto recipients = subscribers;
        for (auto* console : recipients) {
            if (std::find(subscribers.begin(), subscribers.end(), console) != subscribers.end()) {
                console->receiveEvent(event.name, event.values);
            }
        }
    }
}
bool LuauVM::hasTasks() {
    for (auto* console : subscribers) {
        if (console->scene_ && console->scene_->hasTasks()) {
            return true;
        }
    }
    return false;
}

void LuauVM::installEvents() {
    removeEventListeners();
    subscribers.push_back(this);
    for (int op = 0; op < 3; ++op) {
        lua_pushinteger(state_, op);
        lua_pushcclosure(state_, eventAPI, 1);
        lua_setglobal(state_, op == 0 ? "on" : op == 1 ? "off" : "emit");
    }
}
void LuauVM::removeEventListeners() {
    if (state_) {
        for (const auto& listener : listeners_) {
            luaL_unref(state_, LUA_REGISTRYINDEX, listener.reference);
        }
    }
    listeners_.clear();
    subscribers.erase(std::remove(subscribers.begin(), subscribers.end(), this), subscribers.end());
}
int LuauVM::eventAPI(lua_State* L) {
    auto* self = static_cast<LuauVM*>(legacyLuaOwner(L));
    const int op = int(lua_tointeger(L, lua_upvalueindex(1)));
    if (op == 1) {
        const int token = int(luaL_checkinteger(L, 1));
        bool removed = false;
        for (auto it = self->listeners_.begin(); it != self->listeners_.end();) {
            if (it->token == token) {
                luaL_unref(L, LUA_REGISTRYINDEX, it->reference);
                it = self->listeners_.erase(it);
                removed = true;
            } else {
                ++it;
            }
        }
        lua_pushboolean(L, removed);
        return 1;
    }
    std::size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    if (length == 0 || length > 128) {
        return luaL_error(L, "Event name must contain 1 to 128 bytes");
    }
    if (op == 0) {
        luaL_checktype(L, 2, LUA_TFUNCTION);
        if (self->listeners_.size() >= maxListeners) {
            return luaL_error(L, "Event listener limit reached");
        }
        lua_pushvalue(L, 2);
        const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
        const int token = self->nextListener_++;
        bool admitted = false;
        try {
            // Reserve registry slots before publishing the listener/ref pair.
            self->listeners_.reserve(self->listeners_.size() + 1);
            if (std::find(subscribers.begin(), subscribers.end(), self) == subscribers.end()) {
                subscribers.push_back(self);
            }
            self->listeners_.push_back({ScriptText(text, length), token, ref});
            admitted = true;
        } catch (const std::bad_alloc&) {
            luaL_unref(L, LUA_REGISTRYINDEX, ref);
        }
        // No live exception or owning temporary across Lua's error boundary.
        if (!admitted) {
            return luaL_error(L, "Native event listener budget exhausted");
        }
        lua_pushinteger(L, token);
        return 1;
    }
    const int count = lua_gettop(L) - 1;
    if (count > int(maxArguments)) {
        return luaL_error(L, "Events support at most 8 arguments");
    }
    // Validate first, before owning C++ values across a Lua error longjmp.
    for (int i = 2; i <= count + 1; ++i) {
        const int type = lua_type(L, i);
        if (type != LUA_TNIL && type != LUA_TBOOLEAN && type != LUA_TNUMBER &&
            type != LUA_TSTRING) {
            return luaL_error(L, "Event payloads must be nil, boolean, number or string");
        }
        if (type == LUA_TSTRING && lua_rawlen(L, i) > 4096) {
            return luaL_error(L, "Event string exceeds 4096 bytes");
        }
    }
    std::vector<EventValue> values;
    for (int i = 2; i <= count + 1; ++i) {
        switch (lua_type(L, i)) {
        case LUA_TNIL:
            values.emplace_back(std::monostate{});
            break;
        case LUA_TBOOLEAN:
            values.emplace_back(bool(lua_toboolean(L, i)));
            break;
        case LUA_TNUMBER:
            values.emplace_back(double(lua_tonumber(L, i)));
            break;
        default: {
            std::size_t size;
            const char* s = lua_tolstring(L, i, &size);
            values.emplace_back(std::string(s, size));
        }
        }
    }
    lua_pushboolean(L, postEvent(std::string(text, length), std::move(values)));
    return 1;
}
void LuauVM::receiveEvent(const ScriptText& name, const ScriptArray<StoredEventValue>& values) {

    if (scene_ && !scene_->receivesEvents()) {
        return;
    }
    if (!state_) {
        return;
    }
    auto invoke = [&](int reference, bool global) {
        const int base = lua_gettop(state_);
        lua_pushcfunction(state_, traceback);
        if (global) {
            lua_getglobal(state_, name.c_str());
        } else {
            lua_rawgeti(state_, LUA_REGISTRYINDEX, reference);
        }
        if (!lua_isfunction(state_, -1)) {
            lua_settop(state_, base);
            return true;
        }
        for (const auto& value : values) {
            pushValue(state_, value);
        }
        beginBudget();
        int result;
        auto call = [&] { result = lua_pcall(state_, int(values.size()), 0, base + 1); };
        call();
        endBudget();
        if (result != LUA_OK) {
            const char* error = lua_tostring(state_, -1);
            append(Kind::Error, name + ": " + (error ? error : "Unknown callback error"));
        }
        lua_settop(state_, base);
        return result == LUA_OK;
    };
    if (name == "onLevelLoaded" || name == "onLevelFailedToLoad" || name == "OnFocus" ||
        name == "OnFocusLost" || name == "OnUrlOpened" || name == "OnResolutionChanged") {
        if (!invoke(0, true)) {
            lua_pushnil(state_);
            lua_setglobal(state_, name.c_str());
        }
    }
    const auto listeners = listeners_;
    for (const auto& listener : listeners) {
        auto found =
            std::find_if(listeners_.begin(), listeners_.end(), [&](const Listener& current) {
                return current.token == listener.token;
            });
        if (listener.name != name || found == listeners_.end()) {
            continue;
        }
        if (!invoke(listener.reference, false)) {
            found =
                std::find_if(listeners_.begin(), listeners_.end(), [&](const Listener& current) {
                    return current.token == listener.token;
                });
            if (found != listeners_.end()) {
                luaL_unref(state_, LUA_REGISTRYINDEX, found->reference);
                listeners_.erase(found);
            }
        }
    }
}
