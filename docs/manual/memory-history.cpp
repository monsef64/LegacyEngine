// Display-free manual walkthrough; no CMake/CTest target.
#include "editor/editor_history.hpp"
#include <iostream>
int main() {
    World world;
    Entity selected;
    for (int i = 0; i < 20000; ++i) {
        selected = world.create();
        world.add(selected, Transform{});
    }
    EditorHistory history(world, selected);
    for (int i = 0; i < 40; ++i) {
        world.get<Transform>(selected).position.y = float(i + 1);
        history.commit(world, selected);
    }
    const auto bytes = history.storageBytes();
    int count = 0;
    while (history.undo(world, selected)) ++count;
    const bool redo = history.redo(world, selected);
    std::cout << "Retained undo storage=" << bytes << " undo steps=" << count
              << " redo=" << redo << '\n';
    return count > 0 && count < 40 && redo ? 0 : 1;
}
