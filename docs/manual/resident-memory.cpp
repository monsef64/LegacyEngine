// Manual Linux/Windows compilation probe; only Linux runtime verified here.
#include "core/diagnostic_log.hpp"
#include "platform/resident_memory.hpp"
#include <iostream>
int main() {
    Diagnostics::configure(".cache/resident-memory-manual-logs");
    ResidentMemory memory;
    memory.capture();
    if (!memory.available) {
        std::cerr << memory.error << '\n';
        return 1;
    }
    std::uint64_t rss = 0, pss = 0, privateBytes = 0, shared = 0;
    for (const auto& row : memory.rows) {
        rss += row.rss;
        pss += row.pss;
        privateBytes += row.privateBytes;
        shared += row.sharedBytes;
    }
    if (rss != memory.total.rss || pss != memory.total.pss ||
        privateBytes != memory.total.privateBytes || shared != memory.total.sharedBytes) {
        return 1;
    }
    if (!rss || memory.text().empty()) {
        return 1;
    }
    Diagnostics::event("manual.memory", memory.text(), true);
    const std::string payload(60000, 'x');
    for (int i = 0; i < 160; ++i) {
        Diagnostics::event("manual.rotation", payload);
    }
    const auto directory = Diagnostics::directory();
    if (!std::filesystem::exists(directory / "engine.log.1")) {
        return 1;
    }
    for (const auto& item : std::filesystem::directory_iterator(directory)) {
        if (item.is_regular_file() && item.file_size() > Diagnostics::maxBytes) {
            return 1;
        }
    }
    std::filesystem::remove_all(directory);
    std::cout << "RESIDENT_MEMORY_OK rss_bytes=" << rss << " groups=" << memory.rows.size()
              << " mappings=" << memory.total.mappings
              << "; grouped sums reconcile; bounded log rotation verified\n";
}
