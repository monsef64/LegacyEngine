// Manual display-free authoring walkthrough; deliberately not a CMake/CTest target.
#include "editor/script_editor.hpp"
#include <iostream>
int main() {
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1100, 850};
    io.DeltaTime = .1f;
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    editorCodeFont = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(editorCodeFontData), sizeof(editorCodeFontData), 17, &config);
    unsigned char* pixels;
    int w, h;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    AngelRuntime runtime;
    {
        ScriptEditor editor;
        editor.open("data/examples/angelscript/CharacterFPS.as");
        for (int i = 0; i < 30; ++i) {
            ImGui::NewFrame();
            editor.draw();
            ImGui::Render();
        }
        std::cout << "integrated editor rendered; dirty=" << editor.hasUnsaved()
                  << " font atlas=" << w << "x" << h << "\n";
    }
    ImGui::DestroyContext();
}
