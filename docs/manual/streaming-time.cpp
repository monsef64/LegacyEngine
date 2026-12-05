// Deterministic manual streaming admission exercise; no sleeps/test target.
#include "core/streaming_budget.hpp"
#include <cassert>
#include <iostream>
static Streaming::Clock::time_point tick{};
static Streaming::Clock::time_point now() noexcept {
    return tick;
}
int main() {
    using namespace std::chrono_literals;
    Streaming::Budget budget(now);
    budget.limits.time = 10ms;
    {
        Streaming::Work outer(1, budget);
        tick += 2ms;
        {
            Streaming::Work nested(1, budget);
            tick += 3ms;
        }
        assert(budget.stats().elapsed == 5ms);
        tick += 4ms;
        assert(budget.available(1));
        tick += 1ms;
        assert(!budget.available(1)); // account in-flight outer work before its destructor
        bool deferred = false;
        try {
            Streaming::Work rejected(1, budget);
        } catch (const ResourceBudget::Deferred&) {
            deferred = true;
        }
        assert(deferred && budget.stats().operations == 2);
    }
    assert(budget.stats().elapsed == 10ms); // not 13ms (nested double counting)
    tick += 1s;
    assert(budget.stats().elapsed == 10ms); // idle owner time isn't streaming work
    budget.beginFrame();
    try {
        Streaming::Work failed(1, budget);
        tick += 2ms;
        throw 1;
    } catch (int) {
    }
    assert(budget.stats().elapsed == 2ms);
    {
        Streaming::Work active(1, budget);
        tick += 3ms;
        budget.beginFrame(); // unusual reset with a live scope: only new-frame time counts
        tick += 1ms;
    }
    assert(budget.stats().elapsed == 1ms);
    for (int i = 0; i < 1000; ++i) {
        budget.beginFrame();
        {
            Streaming::Work outer(1, budget);
            tick += 1ms;
            {
                Streaming::Work inner(1, budget);
                tick += 1ms;
            }
        }
        assert(budget.stats().elapsed == 2ms);
    }
    std::cout
        << "STREAMING_TIME_OK nested union timing; live-scope admission; idle exclusion; exceptional exit; frame reset; 1000 stable cycles\n";
}
