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
inline std::string luauScriptName(const std::string& path) {
    return std::filesystem::path(path).stem().string();
}
struct LuauAttachmentView {
    std::string path;
    bool enabled;
};
inline std::vector<LuauAttachmentView> scriptAttachments(const LuauScript& script) {
    std::vector<LuauAttachmentView> result;
    for (const auto* item : scriptSlots(script)) {
        result.push_back({item->path, item->enabled});
    }
    return result;
}
