// Native backing test, independent of Lua/SDL runtime; manual invocation only.
#include "scripting/native_storage.hpp"
#include <cassert>
#include <iostream>
#include <variant>
int main() {
    auto& budget = LowMemory::coreBudget();
    budget.logger = nullptr;
    const auto baseline = budget.current();
    const auto initial = budget.usage(LowMemory::Tag::Scripts);
    {
        ScriptDeque<ScriptText> lines;
        lines.emplace_back(8192, 'x');
        ScriptList<ScriptText> tasks;
        tasks.emplace_back(256, 't');
        using Payload = std::variant<bool, double, ScriptText>;
        ScriptArray<Payload> event;
        event.emplace_back(ScriptText(4096, 'e'));
        event.emplace_back(true);
        ScriptText name(128, 'n');
        auto eventCopy = event;
        assert(std::get<ScriptText>(eventCopy[0]) == std::get<ScriptText>(event[0]));
        assert(std::get<ScriptText>(eventCopy[0]).data() != std::get<ScriptText>(event[0]).data());
        ScriptArray<int> query(1024, 7);
        assert(budget.current() > baseline + 8192 + 256 + 4096);
        const auto* storage = query.data();
        const auto live = budget.current();
        auto moved = std::move(query);
        assert(moved.data() == storage && budget.current() == live);
        auto copy = lines;
        assert(copy.front() == lines.front() && budget.current() > live);
        const auto held = budget.usage(LowMemory::Tag::Scripts).current;
        const auto remaining = initial.limit - held;
        assert(budget.acquire(LowMemory::Tag::Scripts, remaining));
        bool rejected = false;
        try {
            moved.reserve(2048);
        } catch (const std::bad_alloc&) {
            rejected = true;
        }
        budget.release(LowMemory::Tag::Scripts, remaining);
        assert(rejected && moved.data() == storage && moved.size() == 1024 && moved[0] == 7);
        assert(budget.usage(LowMemory::Tag::Scripts).current == held);
    }
    assert(budget.current() == baseline);
    assert(budget.usage(LowMemory::Tag::Scripts).blocks == initial.blocks);
    std::cout
        << "SCRIPT_NATIVE_MEMORY_OK text/deque/list/array backing; copy/move; shared-pressure rejection; clean bytes/blocks\n";
}
