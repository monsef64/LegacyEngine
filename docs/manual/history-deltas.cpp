// Display-free manual walkthrough. No test target; no files are written.
#include "editor/editor_history.hpp"
#include <iostream>
int main() {
    World world;
    const auto owner = world.create();
    world.add(owner, Transform{});
    for (int i = 0; i < 1000; ++i) {
        const auto entity = world.create();
        world.add(entity, Transform{});
        world.add(entity, MeshRenderer{});
        world.add(entity, Collider{});
    }
    Entity selection = owner;
    EditorHistory history(world, selection);
    const auto initial = history.storageBytes();
    for (int step = 1; step <= 20; ++step) {
        world.get<Transform>(owner).position.x = float(step);
        history.commit(world, owner);
    }
    const auto retained = history.storageBytes();
    for (int step = 19; step >= 0; --step) {
        if (!history.undo(world, selection) ||
            world.get<Transform>(owner).position.x != float(step)) {
            return 1;
        }
    }
    if (history.canUndo()) {
        return 1;
    }
    for (int step = 1; step <= 20; ++step) {
        if (!history.redo(world, selection) ||
            world.get<Transform>(owner).position.x != float(step)) {
            return 1;
        }
    }
    // Mix delta entries with add/remove-component and entity lifetime snapshots.
    world.add(owner, Collider{});
    history.commit(world, owner);
    world.get<Transform>(owner).scale = {3, 2, 1};
    history.commit(world, owner);
    const auto child = world.create();
    world.add(child, Transform{});
    world.add(child, Parent{owner});
    history.commit(world, child);
    if (!history.undo(world, selection) || world.alive(child)) {
        return 1;
    }
    if (!history.undo(world, selection) || world.get<Transform>(owner).scale.x != 1) {
        return 1;
    }
    if (!history.undo(world, selection) || world.has<Collider>(owner)) {
        return 1;
    }
    if (!history.redo(world, selection) || !world.has<Collider>(owner)) {
        return 1;
    }
    if (!history.redo(world, selection) || world.get<Transform>(owner).scale.x != 3) {
        return 1;
    }
    if (!history.redo(world, selection) || !world.alive(child) ||
        getParent(world, child) != owner) {
        return 1;
    }
    bool assetApplied = false;
    if (!history.performAsset(world, owner, [&](bool forward) { assetApplied = forward; })) {
        return 1;
    }
    world.get<Transform>(owner).position.y = 5;
    history.commit(world, owner);
    if (!history.undo(world, selection) || !assetApplied) {
        return 1;
    }
    if (!history.undo(world, selection) || assetApplied) {
        return 1;
    }
    if (!history.redo(world, selection) || !assetApplied) {
        return 1;
    }
    if (!history.redo(world, selection) || world.get<Transform>(owner).position.y != 5) {
        return 1;
    }
    // A new branch after undo must discard redo, with correct target values.
    if (!history.undo(world, selection)) {
        return 1;
    }
    world.get<Transform>(owner).position.y = 7;
    history.commit(world, owner);
    if (history.canRedo()) {
        return 1;
    }
    if (!history.undo(world, selection) || world.get<Transform>(owner).position.y != 0) {
        return 1;
    }
    EditorHistory components(world, owner);
    const auto componentInitial = components.storageBytes();
    const auto originalFriction = world.get<Collider>(owner).friction;
    for (int step = 1; step <= 20; ++step) {
        world.get<Collider>(owner).friction = float(step) * .02f;
        components.commit(world, owner);
    }
    const auto componentRetained = components.storageBytes();
    for (int step = 19; step >= 0; --step) {
        if (!components.undo(world, selection)) {
            return 1;
        }
        const auto expected = step ? float(step) * .02f : originalFriction;
        if (world.get<Collider>(owner).friction != expected) {
            return 1;
        }
    }
    for (int step = 1; step <= 20; ++step) {
        if (!components.redo(world, selection) ||
            world.get<Collider>(owner).friction != float(step) * .02f) {
            return 1;
        }
    }
    const auto victim = world.create();
    world.add(victim, Transform{});
    components.commit(world, owner);
    world.destroy(victim);
    components.commit(world, owner);
    const auto replacement = world.create();
    world.add(replacement, Transform{});
    components.commit(world, owner);
    if (victim.index != replacement.index || victim.generation == replacement.generation) {
        return 1;
    }
    if (!components.undo(world, selection) || world.has<Transform>(replacement) ||
        world.alive(victim)) {
        return 1;
    }
    if (!components.undo(world, selection) || !world.alive(victim) || world.alive(replacement)) {
        return 1;
    }
    if (!components.redo(world, selection) || world.alive(victim)) {
        return 1;
    }
    if (!components.redo(world, selection) || !world.alive(replacement)) {
        return 1;
    }
    bool action = false;
    if (!components.perform(world, owner, [&](bool forward) {
            action = forward;
            if (forward) {
                world.add(owner, Camera{});
            } else {
                world.remove<Camera>(owner);
            }
        })) {
        return 1;
    }
    if (!components.undo(world, selection) || action || world.has<Camera>(owner)) {
        return 1;
    }
    if (!components.redo(world, selection) || !action || !world.has<Camera>(owner)) {
        return 1;
    }
    if (componentRetained >= componentInitial * 21) {
        return 1;
    }
    std::cout
        << "ENTITY_DELTA_OK component_edits=20; component add/remove; destroy/reused IDs; perform callbacks; baseline_bytes="
        << componentInitial << " retained_bytes=" << componentRetained << '\n';
    if (retained >= initial * 21) {
        return 1;
    }
    std::cout
        << "HISTORY_DELTA_OK transforms=20 undo/redo; mixed components/hierarchy/assets/branching; baseline_bytes="
        << initial << " retained_bytes=" << retained << " full_snapshot_estimate=" << initial * 21
        << '\n';
}
