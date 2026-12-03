// Display-free manual check, not an automated test target.
#include "core/ecs.hpp"
#include <iostream>
struct Payload { char bytes[1024]; };
int main() {
    World world;
    const auto empty = world.storageBytes();
    for (int i = 0; i < 1024; ++i) world.add(world.create(), Payload{});
    auto snapshot = world.snapshot();
    std::cout << "Empty pool bytes=" << empty << " populated=" << world.storageBytes()
              << " snapshot=" << snapshot->storageBytes() << '\n';
    return world.storageBytes() > empty && snapshot->storageBytes() >= 1024 * sizeof(Payload) ? 0 : 1;
}
