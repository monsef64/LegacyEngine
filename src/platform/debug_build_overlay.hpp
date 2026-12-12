#pragma once
#include <algorithm>
#include <cstdio>
#include <imgui.h>

#ifdef NDEBUG
inline constexpr bool legacyDebugBuild = false;
#else
inline constexpr bool legacyDebugBuild = true;
#endif

inline void drawDebugBuildOverlay(ImDrawList* draw,
                                 float fps,
                                 const ImVec2& workPosition,
                                 const ImVec2& workSize) {
#ifndef NDEBUG
    if (!draw) {
        return;
    }
    constexpr const char* debugLabel = "DEBUG BUILD";
    char fpsLabel[32];
    std::snprintf(fpsLabel, sizeof(fpsLabel), "FPS: %.0f", fps);
    const auto debugSize = ImGui::CalcTextSize(debugLabel);
    const auto fpsSize = ImGui::CalcTextSize(fpsLabel);
    constexpr float paddingX = 10.f, paddingY = 6.f, gap = 12.f, margin = 10.f;
    const ImVec2 size(debugSize.x + fpsSize.x + paddingX * 2 + gap + 4.f,
                      std::max(debugSize.y, fpsSize.y) + paddingY * 2);
    const ImVec2 minimum(workPosition.x + margin,
                         std::max(workPosition.y + 4.f,
                                  workPosition.y + workSize.y - size.y - margin));
    const ImVec2 maximum(minimum.x + size.x, minimum.y + size.y);
    draw->AddRectFilled(minimum, maximum, IM_COL32(12, 17, 25, 224), 5.f);
    draw->AddRect(minimum, maximum, IM_COL32(81, 100, 125, 180), 5.f);
    draw->AddRectFilled(ImVec2(minimum.x, minimum.y + 3.f),
                        ImVec2(minimum.x + 3.f, maximum.y - 3.f),
                        IM_COL32(255, 142, 82, 255),
                        2.f);
    const ImVec2 text(minimum.x + paddingX + 3.f, minimum.y + paddingY);
    draw->AddText(text, IM_COL32(255, 166, 108, 255), debugLabel);
    draw->AddText(ImVec2(text.x + debugSize.x + gap, text.y),
                  IM_COL32(228, 235, 245, 255),
                  fpsLabel);
#else
    (void)draw;
    (void)fps;
    (void)workPosition;
    (void)workSize;
#endif
}

inline void drawDebugBuildOverlay(ImDrawList* draw, float fps) {
    const auto* viewport = ImGui::GetMainViewport();
    if (!viewport) {
        return;
    }
    drawDebugBuildOverlay(draw, fps, viewport->WorkPos, viewport->WorkSize);
}
