#include "editor/editor_theme.hpp"
#include <cassert>
#include <cmath>

int main() {
    ImGui::CreateContext();
    applyEditorTheme();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    assert(io.FontDefault != nullptr);
    assert(io.Fonts->Fonts.Size == 2); // UI face plus the separate code-editor face.
    assert(io.FontDefault->LegacySize == 18.0f);

    // Exercise font rasterization and ordinary default-ImGui controls at two
    // framebuffer densities; the theme changes appearance, not widget behavior.
    bool enabled = true;
    float amount = 0.5f;
    for (float density : {1.0f, 2.0f}) {
        io.DisplaySize = ImVec2(1280, 720);
        io.DisplayFramebufferScale = ImVec2(density, density);
        io.DeltaTime = 1.0f / 60;
        io.Fonts->Build();
        assert(io.FontDefault->IsGlyphInFont(0xf07b));
        assert(io.FontDefault->IsGlyphInFont(0xf1c9));
        assert(io.FontDefault->IsGlyphInFont(0xf03e));
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(10, 10));
        ImGui::SetNextWindowSize(ImVec2(420, 220));
        ImGui::Begin("Theme controls");
        ImGui::TextUnformatted("Hierarchy / Inspector: Position 0.125");
        ImGui::Checkbox("Enabled", &enabled);
        ImGui::SliderFloat("Intensity", &amount, 0.0f, 1.0f);
        ImGui::End();
        ImGui::Render();
        assert(ImGui::GetDrawData()->TotalVtxCount > 0);
    }

    auto& style = ImGui::GetStyle();
    assert(style.AntiAliasedLines && style.AntiAliasedFill);
    applyEditorPalette(0);
    assert(style.WindowRounding == 10.0f);
    assert(style.ChildRounding == 8.0f);
    assert(style.FrameRounding == 7.0f);
    assert(style.TabRounding == 7.0f);
    assert(style.Colors[ImGuiCol_CheckMark].z > style.Colors[ImGuiCol_CheckMark].x);
    assert(style.Colors[ImGuiCol_WindowBg].x < 0.2f);
    assert(style.Colors[ImGuiCol_TabSelectedOverline].z >
           style.Colors[ImGuiCol_TabSelectedOverline].x);

    for (int theme = 0; theme < editorThemeCount; ++theme) {
        applyEditorPalette(theme);
        for (const auto& color : style.Colors) {
            assert(std::isfinite(color.x) && color.x >= 0 && color.x <= 1);
            assert(std::isfinite(color.y) && color.y >= 0 && color.y <= 1);
            assert(std::isfinite(color.z) && color.z >= 0 && color.z <= 1);
            assert(std::isfinite(color.w) && color.w >= 0 && color.w <= 1);
        }
        assert(style.FrameRounding == 7.0f);
    }
    applyEditorPalette(1);
    assert(style.Colors[ImGuiCol_WindowBg].x > 0.7f);
    applyEditorPalette(0);
    ImGui::DestroyContext();
}
