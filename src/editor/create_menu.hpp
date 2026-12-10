#pragma once
#include "editor/create_objects.hpp"
#include <imgui.h>
inline int drawCreateItems() {
    int item = -1;
    if (ImGui::BeginMenu("Audio")) {
        if (ImGui::MenuItem("Audio Source")) {
            item = 6;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Cameras")) {
        if (ImGui::MenuItem("Camera")) {
            item = 5;
        }
        if (ImGui::MenuItem("FPS")) {
            item = 13;
        }
        if (ImGui::MenuItem("TPS")) {
            item = 24;
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Character Controller")) {
        item = 12;
    }
    if (ImGui::MenuItem("Empty GameObject")) {
        item = 0;
    }
    if (ImGui::BeginMenu("Environment")) {
        if (ImGui::MenuItem("Clouds")) {
            item = 19;
        }
        if (ImGui::MenuItem("Fog")) {
            item = 20;
        }
        if (ImGui::MenuItem("River")) {
            item = 21;
        }
        if (ImGui::MenuItem("Skybox")) {
            item = 11;
        }
        if (ImGui::MenuItem("Terrain")) {
            item = 18;
        }
        if (ImGui::MenuItem("Water")) {
            item = 23;
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Laser")) {
        item = 16;
    }
    if (ImGui::BeginMenu("Lights")) {
        if (ImGui::MenuItem("DirectionalLight")) {
            item = 7;
        }
        if (ImGui::MenuItem("PointLight")) {
            item = 8;
        }
        if (ImGui::MenuItem("SpotLight")) {
            item = 9;
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("LightShafts")) {
        item = 17;
    }
    if (ImGui::MenuItem("Particles")) {
        item = 15;
    }
    if (ImGui::MenuItem("Raycast")) {
        item = 14;
    }
    if (ImGui::BeginMenu("Shape")) {
        const char* names[]{"Capsule", "Cone", "Cube", "Plane", "Sphere"};
        const int ids[]{1, 2, 3, 10, 4};
        for (int i = 0; i < 5; ++i) {
            if (ImGui::MenuItem(names[i])) {
                item = ids[i];
            }
        }
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Vehicle")) {
        item = 22;
    }
    return item;
}
inline int drawCreateMenu() {
    int item = -1;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("Create")) {
            item = drawCreateItems();
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }
    return item;
}
