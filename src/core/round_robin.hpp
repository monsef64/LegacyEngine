#pragma once
#include <cstddef>

// Ordered owner-thread queues: inspect each entry at most once, starting after
// the last attempted key. The caller updates its cursor on an actual attempt,
// including deferred attempts, and owns invalidation/lifetime of the queue.
template <class Map, class Predicate>
auto nextReadyAfter(Map& queue, const typename Map::key_type& cursor, Predicate&& ready) ->
    typename Map::iterator {
    if (queue.empty()) {
        return queue.end();
    }
    auto it = queue.upper_bound(cursor);
    if (it == queue.end()) {
        it = queue.begin();
    }
    for (std::size_t remaining = queue.size(); remaining; --remaining) {
        if (ready(it->second)) {
            return it;
        }
        if (++it == queue.end()) {
            it = queue.begin();
        }
    }
    return queue.end();
}
