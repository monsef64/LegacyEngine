// Manual bounded draw-list exercise, no graphics context required.
#include "core/fixed_draw_buffer.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
struct Draw {
    unsigned id;
    float distance;
};
int main() {
    FixedDrawBuffer<Draw, 256> list;
    for (int frame = 0; frame < 1000; ++frame) {
        list.clear();
        for (unsigned i = 0; i < 256; ++i) {
            assert(list.push_back({i, float(i)}));
        }
        assert(!list.push_back({999, 999}));
        std::sort(list.begin(), list.end(), [](const Draw& a, const Draw& b) {
            return a.distance > b.distance;
        });
        assert(list.size() == 256 && list[0].id == 255 && list[255].id == 0);
        const auto copy = list;
        assert(copy.size() == 256 && copy[0].id == 255);
    }
    FixedDrawBuffer<Draw, 16> contacts;
    assert(contacts.empty());
    for (unsigned i = 0; i < 16; ++i) {
        assert(contacts.push_back({i, float(i)}));
    }
    assert(!contacts.push_back({17, 17}));
    contacts.clear();
    assert(contacts.empty() && contacts.begin() == contacts.end());
    std::cout
        << "FIXED_DRAW_BUFFER_OK 1000 full lists; overflow preservation; sort/copy; contact limit; reset\n";
}
