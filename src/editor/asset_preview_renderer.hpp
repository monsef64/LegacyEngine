#pragma once
#include "assets/cubemap.hpp"
#include "assets/texture_preview.hpp"
#include "editor/asset_preview_ui.hpp"
#include "editor/rotation_editor.hpp"
#include "models/model_asset.hpp"
#include "rendering/renderer.hpp"
#include "rendering/scene_surface.hpp"
#include "scene/camera.hpp"

// Explicit, in-memory asset viewer. No inventory scans, thumbnail jobs,
// disk cache, readbacks, or background warmup.
class AssetPreviewRenderer {
    Renderer& renderer_;
    ProjectIO::Meshes meshes_;
    MaterialTextureCache textures_;
    std::unique_ptr<World> world_;
    SceneSurface surface_;
    OrbitCamera camera_;
    std::string path_, error_;
    std::filesystem::path root_;
    unsigned revision_ = 0;
    bool visible_ = false;

    void release() {
        world_.reset();
        surface_.clear();
        textures_.clear();
    }

  public:
    AssetPreviewRenderer(Renderer& renderer, ProjectIO::Meshes meshes)
        : renderer_(renderer), meshes_(meshes) {}
    void open(const AssetManager& assets, const std::string& path) {
        release();
        path_ = path;
        root_ = assets.root;
        revision_ = modelAssetRevision;
        visible_ = true;
        error_.clear();
        camera_ = {};
        camera_.distance = 3;
        camera_.target = {0, 0, 0};
        try {
            const bool hdr = AssetManager::extension(path) == ".hdr" || compressedHDRAsset(path);
            if (materialAsset(path) || cubemapAsset(path) || hdr) {
                world_ = std::make_unique<World>();
                auto entity = world_->create();
                if (materialAsset(path)) {
                    loadMaterial(assets, path);
                    world_->add(entity, Transform{});
                    MeshRenderer mesh{meshes_[3]};
                    mesh.material = path;
                    world_->add(entity, mesh);
                    auto light = world_->create();
                    Transform pose;
                    pose.rotation = rotationFromEuler({-40, -30, 0});
                    world_->add(light, pose);
                    DirectionalLight sun;
                    sun.intensity = 1.7f;
                    sun.shadows = false;
                    world_->add(light, sun);
                } else {
                    Skybox sky;
                    if (hdr) {
                        sky.type = 1;
                        sky.hdr = path;
                    } else {
                        sky.cubemap = path;
                    }
                    world_->add(entity, sky);
                }
            } else if (!textureAsset(path)) {
                throw std::runtime_error("This asset type has no viewer.");
            }
        } catch (const std::exception& e) {
            error_ = e.what();
            world_.reset();
        }
    }
    void draw(const AssetManager& assets) {
        if (!visible_ || root_ != assets.root) {
            visible_ = false;
            release();
            return;
        }
        if (revision_ != modelAssetRevision) {
            open(assets, path_);
        }
        ImGui::SetNextWindowSize(ImVec2(760, 600), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Asset Viewer", &visible_)) {
            ImGui::TextWrapped("%s", path_.c_str());
            try {
                unsigned texture = 0;
                int width = 1, height = 1;
                const float availableWidth = std::max(1.f, ImGui::GetContentRegionAvail().x);
                const float availableHeight = std::max(1.f, ImGui::GetContentRegionAvail().y - 30);
                if (world_) {
                    width = std::clamp(int(availableWidth), 1, 2048);
                    height = std::clamp(int(availableHeight), 1, 2048);
                    GLint draw = 0, read = 0, viewport[4];
                    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
                    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
                    glGetIntegerv(GL_VIEWPORT, viewport);
                    auto restore = [&] {
                        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
                        glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
                        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                    };
                    try {
                        surface_.resize(width, height);
                        glBindFramebuffer(GL_FRAMEBUFFER, surface_.framebuffer);
                        renderer_.setAssetRoot(assets.root);
                        renderer_.draw(*world_,
                                       camera_.viewProjection(float(width) / height),
                                       width,
                                       height,
                                       camera_.position(),
                                       0,
                                       0,
                                       false);
                    } catch (...) {
                        restore();
                        throw;
                    }
                    restore();
                    texture = surface_.texture;
                } else if (error_.empty()) {
                    textures_.beginFrame();
                    texture = textures_.get(assets, path_, error_);
                    if (texture) {
                        GLint binding = 0;
                        glGetIntegerv(GL_TEXTURE_BINDING_2D, &binding);
                        glBindTexture(GL_TEXTURE_2D, texture);
                        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
                        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
                        glBindTexture(GL_TEXTURE_2D, binding);
                    }
                }
                if (texture) {
                    const float scale = std::min(availableWidth / std::max(1, width),
                                                 availableHeight / std::max(1, height));
                    const auto origin = ImGui::GetCursorScreenPos();
                    ImGui::SetCursorScreenPos(
                        ImVec2(origin.x + std::max(0.f, (availableWidth - width * scale) * .5f),
                               origin.y + std::max(0.f, (availableHeight - height * scale) * .5f)));
                    ImGui::Image(static_cast<ImTextureID>(texture),
                                 ImVec2(width * scale, height * scale),
                                 ImVec2(0, 1),
                                 ImVec2(1, 0));
                    if (world_ && ImGui::IsItemHovered()) {
                        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) ||
                            ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                            camera_.orbit(camera_.target,
                                          ImGui::GetIO().MouseDelta.x,
                                          ImGui::GetIO().MouseDelta.y);
                        }
                        camera_.zoom(ImGui::GetIO().MouseWheel);
                    }
                }
            } catch (const std::exception& e) {
                error_ = e.what();
            }
            if (!error_.empty()) {
                ImGui::TextWrapped("%s", error_.c_str());
            }
        }
        ImGui::End();
    }
};
