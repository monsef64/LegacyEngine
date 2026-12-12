#pragma once
#include "editor/inspector.hpp"
#include "models/model_asset.hpp"
#include "rendering/renderer.hpp"
#include "rendering/scene_surface.hpp"
#include "scene/camera.hpp"
#include <array>

class ModelPreviewWindow {
    std::unique_ptr<World> world_;
    Entity owner_;
    Json document_;
    std::string path_, error_;
    std::filesystem::path root_;
    SceneSurface surface_;
    OrbitCamera camera_;
    int clip_ = 0;
    float time_ = 0, fadeSeconds_ = .25f, fadeElapsed_ = 0, fadeDuration_ = 0, sourceDuration_ = 1;
    bool blendClips_ = true;
    std::array<float, 12> lastView_{};
    bool rendered_ = false, streaming_ = false, boundsPending_ = false;
    unsigned openedRevision_ = ~0u;
    bool playing_ = false, loop_ = true, bind_ = true;

    static const Json& emptyModelClips() {
        static const Json empty = Json::array();
        return empty;
    }

  public:
    bool visible = false;
    void open(const AssetManager& assets, const std::string& path, Renderer& renderer) {
        visible = true;
        if (world_ && root_ == assets.root && path_ == path &&
            openedRevision_ == modelAssetRevision) {
            return;
        }
        error_.clear();
        root_ = assets.root;
        path_ = path;
        try {
            const auto docOwner = modelMetadata(assets, path);
            const auto& doc = *docOwner;
            const auto& clips =
                doc.contains("animations") ? doc.at("animations") : emptyModelClips();
            if (!clips.is_array() || clips.size() > 256) {
                throw std::runtime_error("Invalid model animation list");
            }
            for (const auto& clip : clips) {
                const auto name = clip.at("name").get<std::string>();
                const auto duration = clip.at("duration").get<float>();
                if (name.size() > 4096 || !std::isfinite(duration) || duration <= 0 ||
                    duration > 86400) {
                    throw std::runtime_error("Invalid model animation metadata");
                }
            }
            if (doc.at("version") == 2 && (!doc.at("parts").is_array() || doc.at("parts").empty() ||
                                           doc.at("parts").size() > 1024)) {
                throw std::runtime_error("Invalid model parts");
            }
            auto world = std::make_unique<World>();
            auto owner = world->create();
            world->add(owner, Transform{});
            world->add(owner, Animation{});
            if (doc.at("version") == 2) {
                const float bundleScale = modelImportScale(doc);
                for (const auto& p : doc.at("parts")) {
                    const auto meshPath = p.at("mesh").get<std::string>();
                    const auto childDocument = modelMetadata(assets, meshPath);
                    Transform partTransform;
                    if (!modelSettingsReference(*childDocument, path)) {
                        partTransform.scale = {bundleScale, bundleScale, bundleScale};
                    }
                    auto e = world->create();
                    world->add(e, partTransform);
                    world->add(e, Parent{owner});
                    MeshRenderer mesh;
                    mesh.model = meshPath;
                    mesh.material = p.at("material");
                    world->add(e, mesh);
                }
            } else {
                MeshRenderer mesh;
                mesh.model = path;
                world->add(owner, mesh);
            }
            auto sun = world->create();
            world->add(sun, Transform{});
            DirectionalLight light;
            light.shadows = false;
            light.intensity = 1.6f;
            world->add(sun, light);
            auto fill = world->create();
            Transform fillPose;
            fillPose.rotation = axisAngle({0, 1, 0}, radians(160));
            world->add(fill, fillPose);
            DirectionalLight fillLight;
            fillLight.intensity = .55f;
            fillLight.shadows = false;
            world->add(fill, fillLight);
            Vec3 low{}, high{};
            boundsPending_ = !renderer.modelBounds(assets, path, low, high, 0, true);
            camera_ = {};
            if (!boundsPending_) {
                camera_.target = (low + high) * .5f;
                camera_.distance = std::max(.1f, std::sqrt(dot(high - low, high - low)) * 1.5f);
            }
            openedRevision_ = modelAssetRevision;
            root_ = assets.root;
            path_ = path;
            document_ = std::move(doc);
            world_ = std::move(world);
            owner_ = owner;
            clip_ = 0;
            time_ = 0;
            playing_ = false;
            bind_ = true;
            fadeDuration_ = 0;
            rendered_ = false;
        } catch (const std::exception& e) {
            error_ = e.what();
            world_.reset();
            document_ = {};
            surface_.clear();
        }
    }
    void draw(const AssetManager& assets, Renderer& renderer, World& level, float dt) {
        if (!visible) {
            world_.reset();
            document_ = {};
            surface_.clear();
            playing_ = false;
            return;
        }
        if (root_ != assets.root) {
            world_.reset();
            document_ = {};
            surface_.clear();
            visible = false;
            return;
        }
        if (world_ && openedRevision_ != modelAssetRevision) {
            open(assets, path_, renderer);
        }
        ImGui::SetNextWindowSize(ImVec2(760, 600), ImGuiCond_FirstUseEver);
        if (ImGui::Begin("Model Viewer", &visible)) {
            ImGui::TextWrapped("%s", path_.c_str());
            if (world_) {
                if (boundsPending_) {
                    try {
                        Vec3 low{}, high{};
                        if (renderer.modelBounds(assets, path_, low, high, 0, true)) {
                            camera_.target = (low + high) * .5f;
                            camera_.distance =
                                std::max(.1f, std::sqrt(dot(high - low, high - low)) * 1.5f);
                            boundsPending_ = false;
                            rendered_ = false;
                        } else {
                            ImGui::TextUnformatted("Loading model geometry...");
                        }
                    } catch (const std::exception& e) {
                        error_ = e.what();
                        boundsPending_ = false;
                    }
                }
                static const Json emptyClips = Json::array();
                const auto& clips =
                    document_.contains("animations") ? document_.at("animations") : emptyClips;
                const bool hasClips = !clips.empty();
                float duration = hasClips ? clips.at(clip_).at("duration").get<float>() : 0;
                if (playing_ && duration > 0) {
                    time_ += std::clamp(dt, 0.f, .25f);
                    if (time_ >= duration) {
                        if (loop_) {
                            time_ = std::fmod(time_, duration);
                        } else {
                            time_ = duration;
                            playing_ = false;
                        }
                    }
                }
                auto& a = world_->get<Animation>(owner_);
                if (playing_ && fadeDuration_ > 0) {
                    fadeElapsed_ += std::clamp(dt, 0.f, .25f);
                    a.blendWeight = std::min(1.f, fadeElapsed_ / fadeDuration_);
                    a.blendSourceTime += std::clamp(dt, 0.f, .25f);
                    if (a.blendSourceTime > sourceDuration_) {
                        a.blendSourceTime =
                            loop_ ? std::fmod(a.blendSourceTime, sourceDuration_) : sourceDuration_;
                    }
                    if (a.blendWeight >= 1) {
                        fadeDuration_ = 0;
                        a.blendFrozenPose.clear();
                    }
                }

                a.model = path_;
                a.modelAnimation = clip_;
                a.poseActive = hasClips && !bind_;
                a.time = time_;
                const std::array<float, 12> view{time_,
                                                 float(clip_),
                                                 a.blendWeight,
                                                 camera_.yaw,
                                                 camera_.pitch,
                                                 camera_.distance,
                                                 camera_.target.x,
                                                 camera_.target.y,
                                                 camera_.target.z,
                                                 bind_ ? 1.f : 0.f,
                                                 float(modelAssetRevision),
                                                 float(fadeDuration_)};
                if (!rendered_ || view != lastView_ || streaming_ || boundsPending_ ||
                    renderer.streaming()) {
                    GLint draw = 0, read = 0, viewport[4];
                    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
                    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
                    glGetIntegerv(GL_VIEWPORT, viewport);
                    try {
                        surface_.resize(720, 405);
                        glBindFramebuffer(GL_FRAMEBUFFER, surface_.framebuffer);
                        renderer.setAssetRoot(assets.root);
                        renderer.draw(*world_,
                                      camera_.viewProjection(720.f / 405),
                                      720,
                                      405,
                                      camera_.position(),
                                      0,
                                      0,
                                      false);
                    } catch (const std::exception& e) {
                        error_ = e.what();
                    }
                    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
                    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
                    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
                    rendered_ = true;
                    streaming_ = renderer.streaming();
                    lastView_ = view;
                }
                ImGui::BeginChild(
                    "Model view and settings",
                    ImVec2(0,
                           hasClips ? std::max(1.f, ImGui::GetContentRegionAvail().y - 230.f) : 0),
                    false);
                const float availableWidth = std::max(1.f, ImGui::GetContentRegionAvail().x);
                const float reserved = 50.f;
                float width = std::min(availableWidth,
                                       std::max(1.f, ImGui::GetContentRegionAvail().y - reserved) *
                                           720 / 405);
                ImGui::Image(static_cast<ImTextureID>(surface_.texture),
                             ImVec2(width, width * 405 / 720),
                             ImVec2(0, 1),
                             ImVec2(1, 0));
                if (ImGui::IsItemHovered()) {
                    if ((ImGui::IsMouseDragging(ImGuiMouseButton_Right) ||
                         ImGui::IsMouseDragging(ImGuiMouseButton_Left))) {
                        camera_.orbit(camera_.target,
                                      ImGui::GetIO().MouseDelta.x,
                                      ImGui::GetIO().MouseDelta.y);
                    }
                    camera_.zoom(ImGui::GetIO().MouseWheel);
                }
                if (ImGui::CollapsingHeader("Model settings")) {
                    drawModelImportInspector(level, assets, path_);
                }
                ImGui::EndChild();
                if (hasClips) {
                    ImGui::SeparatorText("Animation player");
                    const auto label =
                        hasClips ? clips[clip_].at("name").get<std::string>() : "No animations";
                    if (ImGui::BeginCombo("Animation", label.c_str())) {
                        for (int i = 0; i < int(clips.size()); ++i) {
                            ImGui::PushID(i);
                            if (ImGui::Selectable(clips[i].at("name").get<std::string>().c_str(),
                                                  clip_ == i)) {
                                if (i != clip_ && blendClips_ && playing_ && fadeSeconds_ > 0) {
                                    if (a.blendWeight < 1) {
                                        auto source = a.blendFrozenPose.empty()
                                                          ? modelLocalTRS(document_,
                                                                          a.blendSourceAnimation,
                                                                          a.blendSourceTime)
                                                          : a.blendFrozenPose;
                                        auto target = modelLocalTRS(document_, clip_, time_);
                                        for (std::size_t n = 0; n < target.size(); ++n) {
                                            float w = a.blendWeight;
                                            target[n] = {
                                                source[n].position +
                                                    (target[n].position - source[n].position) * w,
                                                source[n].scale +
                                                    (target[n].scale - source[n].scale) * w,
                                                nlerp(source[n].rotation, target[n].rotation, w)};
                                        }
                                        a.blendFrozenPose = std::move(target);
                                    } else {
                                        a.blendFrozenPose.clear();
                                    }
                                    a.blendSourceAnimation = bind_ ? -1 : clip_;
                                    a.blendSourceTime = time_;
                                    sourceDuration_ = duration;
                                    fadeElapsed_ = 0;
                                    fadeDuration_ = std::min(fadeSeconds_,
                                                             clips[i].at("duration").get<float>());
                                    a.blendWeight = 0;
                                } else {
                                    a.blendWeight = 1;
                                    a.blendFrozenPose.clear();
                                    fadeDuration_ = 0;
                                }
                                clip_ = i;
                                time_ = 0;
                                bind_ = false;
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::Checkbox("Blend clip changes", &blendClips_);
                    ImGui::SliderFloat("Cross-fade seconds", &fadeSeconds_, 0, 5, "%.2f s");
                    if (ImGui::SliderFloat(
                            "Time", &time_, 0, std::max(duration, .001f), "%.3f s")) {
                        bind_ = false;
                        playing_ = false;
                        fadeDuration_ = 0;
                        a.blendWeight = 1;
                        a.blendFrozenPose.clear();
                    }
                    ImGui::Text("Duration: %.3f seconds", duration);
                    if (ImGui::Button("Play")) {
                        if (time_ >= duration) {
                            time_ = 0;
                        }
                        playing_ = true;
                        bind_ = false;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Pause")) {
                        playing_ = false;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Stop")) {
                        fadeDuration_ = 0;
                        a.blendWeight = 1;
                        a.blendFrozenPose.clear();
                        playing_ = false;
                        time_ = 0;
                        bind_ = false;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Reset")) {
                        fadeDuration_ = 0;
                        a.blendWeight = 1;
                        a.blendFrozenPose.clear();
                        playing_ = false;
                        time_ = 0;
                        bind_ = true;
                    }
                    ImGui::SameLine();
                    ImGui::Checkbox("Loop", &loop_);
                }
                ImGui::TextDisabled(
                    "Left/right-drag to orbit; scroll to zoom. Reset restores bind pose.");
            }
            if (!error_.empty()) {
                ImGui::TextWrapped("%s", error_.c_str());
            }
        }
        ImGui::End();
    }
};
