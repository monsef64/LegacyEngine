#pragma once
#include "editor/editor_palette.hpp"
#include "editor_code_font.hpp"
#include "editor_font.hpp"
#include "editor_icons.hpp"
#include <imgui.h>
inline ImFont* editorCodeFont = nullptr;

// Apply once after context creation. The SDL/OpenGL backends bake fonts at the
// current framebuffer density (including when moving between DPI displays).
inline void applyEditorTheme() {
    ImGuiIO& io = ImGui::GetIO();
    ImFontConfig font;
    font.FontDataOwnedByAtlas = false; // Embedded storage lives for the process.
    font.OversampleH = 3;
    font.OversampleV = 2;
    font.PixelSnapH = false;
    io.FontDefault = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(editorFontData), sizeof(editorFontData), 18.0f, &font);

    static const ImWchar iconRanges[]{0xf000, 0xf8ff, 0};
    ImFontConfig icons;
    icons.MergeMode = true;
    icons.FontDataOwnedByAtlas = false;
    icons.PixelSnapH = true;
    icons.GlyphMinAdvanceX = 20;
    io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(editorIconData), sizeof(editorIconData), 18, &icons, iconRanges);
    ImFontConfig code;
    code.FontDataOwnedByAtlas = false;
    editorCodeFont = io.Fonts->AddFontFromMemoryTTF(
        const_cast<unsigned char*>(editorCodeFontData), sizeof(editorCodeFontData), 17.0f, &code);
    applyEditorPalette(0);
}
