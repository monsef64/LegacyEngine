#pragma once
#include "../../third_party/stb/stb_image.h"
#include "assets/texture_preview.hpp"
#include "models/model_asset.hpp"
#include "rendering/shader_data.hpp"
#include <SDL3/SDL.h>
#include <glad/gl.h>
#include <imgui.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

inline GLuint folderAssetTexture() {
    static GLuint texture = 0;
    static bool attempted = false;
    if (attempted) {
        return texture;
    }
    attempted = true;
    try {
        const char* base = SDL_GetBasePath();
        const auto root = engineDataRoot.empty()
                              ? std::filesystem::path(base ? base : ".") / "data"
                              : engineDataRoot;
        const auto path = root / "editor/folder-icon.png";
        const auto bytes = std::filesystem::file_size(path);
        if (!bytes || bytes > 4 * 1024 * 1024) {
            throw std::runtime_error("Invalid folder icon size");
        }
        std::vector<unsigned char> data(static_cast<std::size_t>(bytes));
        std::ifstream input(path, std::ios::binary);
        input.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
        int width = 0, height = 0, channels = 0;
        if (!input || !stbi_info_from_memory(data.data(), int(data.size()), &width, &height,
                                             &channels) ||
            width <= 0 || height <= 0 || width > 512 || height > 512) {
            throw std::runtime_error("Invalid folder icon dimensions");
        }
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
            stbi_load_from_memory(data.data(), int(data.size()), &width, &height, &channels, 4),
            stbi_image_free);
        if (!pixels) {
            throw std::runtime_error("Cannot decode folder icon");
        }
        GLint active, binding, pbo, alignment, row, rows, columns;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
        glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &pbo);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &rows);
        glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &columns);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     pixels.get());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, GLuint(binding));
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, GLuint(pbo));
        glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, row);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, rows);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, columns);
        glActiveTexture(GLenum(active));
    } catch (const std::exception& error) {
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Folder icon: %s", error.what());
    }
    return texture;
}

// Font Awesome Free Solid glyphs, merged into the embedded editor font.
inline const char* assetIcon(const std::string& path, bool folder = false) {
    if (folder) {
        return "\xef\x81\xbc"; // folder-open
    }
    auto ext = AssetManager::extension(path);
    if ((ext == ".luau" || ext == ".lua" || ext == ".ls")) {
        return "\xef\x87\x89"; // file-code
    }
    if (ext == ".terrain") {
        return "\xef\x9b\xbc";
    }
    if (ext == ".controller") {
        return "\xef\x80\x88"; // Animator controller
    }
    if (ext == ".prefab") {
        return "\xef\x86\xb2";
    }
    if (ext == ".cubemap") {
        return "\xef\x9e\xa2";
    }
    if (ext == ".mat") {
        return "\xef\x81\x82"; // material sphere
    }
    if (textureAsset(path)) {
        return "\xef\x87\x85"; // file-image
    }
    if (ext == ".mesh" || ext == ".model" || ext == ".lemesh" || ext == ".m3d" || ext == ".vox" ||
        ext == ".obj" || ext == ".fbx") {
        return "\xef\x86\xb2"; // cube
    }
    if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") {
        return "\xef\x80\xa8"; // volume-high
    }
    if (ext == ".txt" || ext == ".json" || ext == ".md") {
        return "\xef\x85\x9c"; // file-lines
    }
    return "\xef\x85\x9b"; // file
}
inline void fileBadge(const std::string& path,
                      ImVec2 pos,
                      bool folder = false,
                      unsigned thumbnail = 0,
                      float size = 32,
                      bool flip = false) {
    auto* draw = ImGui::GetWindowDrawList();
    if (thumbnail) {
        draw->AddImage(static_cast<ImTextureID>(thumbnail),
                       ImVec2(pos.x, pos.y),
                       ImVec2(pos.x + size, pos.y + size),
                       (flip || modelAsset(path)) ? ImVec2(0, 1) : ImVec2(0, 0),
                       (flip || modelAsset(path)) ? ImVec2(1, 0) : ImVec2(1, 1));
        return;
    }
    draw->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), IM_COL32(35, 45, 60, 255), 4);
    if (folder) {
        if (const auto texture = folderAssetTexture()) {
            auto tint = ImGui::GetStyle().Colors[ImGuiCol_CheckMark];
            tint.w = 1;
            draw->AddImage(static_cast<ImTextureID>(texture),
                           pos,
                           ImVec2(pos.x + size, pos.y + size),
                           ImVec2(0, 0),
                           ImVec2(1, 1),
                           ImGui::ColorConvertFloat4ToU32(tint));
            return;
        }
    }
    const char* icon = assetIcon(path, folder);
    const float fontSize = ImGui::GetFontSize() * size / 32;
    const float width = ImGui::CalcTextSize(icon).x * size / 32;
    draw->AddText(ImGui::GetFont(),
                  fontSize,
                  ImVec2(pos.x + (size - width) * .5f, pos.y + (size - fontSize) * .5f),
                  IM_COL32(160, 185, 215, 255),
                  icon);
}
inline void fileIcon(const std::string& path, bool folder = false, unsigned thumbnail = 0) {
    auto pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(36, 32));
    fileBadge(path, pos, folder, thumbnail);
    ImGui::SameLine();
}
