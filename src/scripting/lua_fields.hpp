#pragma once
#include "core/components.hpp"
#include <filesystem>
struct LegacyExportField {
    std::string name, type, text;
    float number = 0;
    bool boolean = false;
    Entity entity{};
    Vec3 vector{};
    bool initiallyNil = false;
};
inline std::string luaScriptName(const std::string& path) {
    return std::filesystem::path(path).stem().string();
}
struct LuaAttachmentView {
    std::string path;
    bool enabled;
};
inline std::vector<LuaAttachmentView> scriptAttachments(const LuaScript& script) {
    return {{script.path, script.enabled}};
}
