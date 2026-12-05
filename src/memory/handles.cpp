#include "memory/handles.hpp"
#include <cstring>
namespace LowMemory {
#ifndef NDEBUG
bool DebugNames::add(const char* name) noexcept {
    auto id = nameId(name);
    auto len = std::strlen(name);
    if (len >= sizeof(entries[0].text)) {
        return false;
    }
    for (const auto& e : entries) {
        if (e.used && e.id == id) {
            return std::strcmp(e.text, name) == 0;
        }
    }
    for (auto& e : entries) {
        if (!e.used) {
            e.id = id;
            std::memcpy(e.text, name, len + 1);
            e.used = true;
            return true;
        }
    }
    return false;
}
const char* DebugNames::find(std::uint32_t id) const noexcept {
    for (const auto& e : entries) {
        if (e.used && e.id == id) {
            return e.text;
        }
    }
    return nullptr;
}
#endif
} // namespace LowMemory
