// Manual ordered pending-queue fairness check; no asynchronous timing dependency.
#include "core/round_robin.hpp"
#include <cassert>
#include <iostream>
#include <map>
int main() {
    struct Pending {
        bool ready;
        unsigned attempts = 0;
    };
    std::map<int, Pending> queue{{10, {true}}, {20, {false}}, {30, {true}}, {40, {true}}};
    int cursor = 0;
    auto choose = [&] {
        auto it = nextReadyAfter(queue, cursor, [](auto& p) { return p.ready; });
        if (it != queue.end()) {
            cursor = it->first;
            ++it->second.attempts;
        }
        return it;
    };
    for (int i = 0; i < 3000; ++i) {
        auto it = choose();
        assert(it != queue.end()); // Pretend every attempted result defers indefinitely.
    }
    assert(queue.at(10).attempts == 1000 && queue.at(30).attempts == 1000 &&
           queue.at(40).attempts == 1000);
    assert(queue.at(20).attempts == 0);
    queue.erase(cursor); // remembered key needn't still exist
    assert(choose() != queue.end());
    for (auto& item : queue) {
        item.second.ready = false;
    }
    assert(choose() == queue.end());
    queue.clear();
    assert(choose() == queue.end());
    queue.emplace(5, Pending{true});
    assert(choose()->first == 5);
    std::cout
        << "STREAMING_FAIRNESS_OK 3000 deferred rotations; no head-of-line starvation; nonready skip; erased cursor; empty/repopulated queue\n";
}
