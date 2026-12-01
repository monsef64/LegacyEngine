// Display-free manual UI walkthrough; no automated test/CTest target.
#include "editor/reference_picker.hpp"
#include <iostream>
int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {900, 700};
    io.DeltaTime = 1.f / 60;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    World world;
    auto root = world.create(), child = world.create(), other = world.create();
    world.add(root, Transform{});
    world.add(root, ObjectName{"Parent without body"});
    world.add(child, Transform{});
    world.add(child, ObjectName{"Matching child"});
    world.add(child, RigidBody{});
    world.add(other, ObjectName{"Unrelated"});
    setParent(world, child, root);
    Entity assigned;
    for (int frame = 0; frame < 3; ++frame) {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({600, 600});
        ImGui::Begin("Inspector walkthrough");
        ImGui::PushID("Body");
        ImGui::OpenPopup("Choose reference");
        ImGui::PopID();
        referencePicker("Body", world, assigned, "RigidBody");
        ImGui::End();
        ImGui::Render();
    }
    std::cout << "body child=" << referenceCandidate(world, child, "RigidBody")
              << " parent=" << referenceCandidate(world, root, "RigidBody")
              << " any object=" << referenceCandidate(world, other, "GameObject")
              << " mapped body payload=" << inspectorComponentName(1)
              << " timer payload=" << inspectorComponentName(35) << '\n';
    world.destroy(child);
    std::cout << "destroyed body accepted=" << referenceCandidate(world, child, "RigidBody")
              << " popup rendered three frames\n";
    ImGui::DestroyContext();
}
