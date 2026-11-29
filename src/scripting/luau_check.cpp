#include "scripting/luau_runtime.hpp"
#include <iostream>
#include <string>

// Newline-delimited records: severity<TAB>row<TAB>column<TAB>message.
// Source arrives on stdin, including unsaved editor buffers. Never executes it.
int main() {
    std::string source;
    char buffer[4096];
    while (std::cin.read(buffer, sizeof(buffer)) || std::cin.gcount()) {
        source.append(buffer, static_cast<std::size_t>(std::cin.gcount()));
        if (source.size() > 64 * 1024) {
            break;
        }
    }
    bool failed = false;
    for (auto diagnostic : LuauRuntime::checkSource(source)) {
        for (auto& c : diagnostic.message) {
            if (c == '\n' || c == '\r' || c == '\t') {
                c = ' ';
            }
        }
        std::cout << diagnostic.severity << '\t' << diagnostic.row << '\t' << diagnostic.column
                  << '\t' << diagnostic.message << '\n';
        failed |= diagnostic.severity == 0;
    }
    return failed ? 1 : 0;
}
