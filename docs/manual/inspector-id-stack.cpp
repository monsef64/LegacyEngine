// Manual display-free particle Inspector walkthrough; no automated test target.
#include "editor/inspector.hpp"
#include <iostream>
int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1100, 900};
    io.DeltaTime = 1.f / 60;
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    ParticleSystem particles;
    for (int frame = 0; frame < 3; ++frame) {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({1000, 3000});
        ImGui::Begin("Inspector");
        const int before = ImGui::GetCurrentWindow()->IDStack.Size;
        drawParticleSettings(particles, nullptr);
        const int after = ImGui::GetCurrentWindow()->IDStack.Size;
        std::cout << "Frame " << frame << " ID stack before=" << before
                  << " after=" << after << " delta=" << after - before << '\n';
        ImGui::End();
        ImGui::Render();
    }
    ImGui::DestroyContext();
}
