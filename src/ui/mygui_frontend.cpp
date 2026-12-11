#include "ui/mygui_frontend.hpp"

#include "assets/assets.hpp"
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include "editor/create_objects.hpp"
#include "editor/editor_history.hpp"
#include "editor/editor_settings.hpp"
#include "editor/object_clipboard.hpp"
#include "editor/recent_projects.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/scene_picking.hpp"
#include "editor/selection.hpp"
#include "editor_qt/play_mode.hpp"
#include "levels/level_system.hpp"
#include "models/collider_source.hpp"
#include "platform/project_dialog.hpp"
#include "project/game_export.hpp"
#include "project/input_settings_io.hpp"
#include "project/layers.hpp"
#include "project/project_assets.hpp"
#include "project/project_backup.hpp"
#include "project/project_creation.hpp"
#include "project/project_document.hpp"
#include "project/project_io.hpp"
#include "project/tags.hpp"
#include "rendering/renderer.hpp"
#include "scene/camera.hpp"
#include "scene/editor_grid.hpp"
#include "scene/scene_camera.hpp"
#include "scripting/luau_runtime.hpp"
#include "terrain/terrain_io.hpp"
#include "ui/mygui_input_bridge.hpp"

#include <MyGUI_Button.h>
#include <MyGUI_ComboBox.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_Gui.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_MenuBar.h>
#include <MyGUI_MenuControl.h>
#include <MyGUI_MenuItem.h>
#include <MyGUI_OpenGL3Platform.h>
#include <MyGUI_PointerManager.h>
#include <MyGUI_PopupMenu.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_TabControl.h>
#include <MyGUI_TabItem.h>
#include <MyGUI_TextBox.h>
#include <MyGUI_UString.h>
#include <glad/gl.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr const char* kFontName = "DejaVuSansFontGenerated_15";
constexpr int kMenuHeight = 27;
constexpr int kToolbarHeight = 34;
constexpr int kFooterHeight = 25;
// MyGUI ComboBox::MaxListLength is a pixel height, not a number of items.
constexpr int kComboPopupMaxHeight = 200;
constexpr std::size_t kMaxUiImageBytes = 64u * 1024u * 1024u;

struct UiRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + width && py < y + height;
    }
};

std::filesystem::path myGuiResourceDirectory() {
    const auto valid = [](const std::filesystem::path& path) {
        std::error_code error;
        return std::filesystem::is_regular_file(path / "MyGUI_Core.xml", error) && !error;
    };
    const auto current = std::filesystem::current_path() / "data" / "mygui";
    if (valid(current)) {
        return current;
    }
    const char* basePath = SDL_GetBasePath();
    if (basePath) {
        const auto executable = std::filesystem::u8path(basePath) / "data" / "mygui";
        if (valid(executable)) {
            return executable;
        }
    }
    throw std::runtime_error(
        "MyGUI resources were not found. Keep the packaged data/mygui folder beside the editor.");
}

MyGUI::Colour darkThemePanelTint(const MyGUI::Colour& colour) {
    // The previous BlueWhite panel skin was nearly white; preserve the intended
    // dark panel palette when tinting the darker MyGUI demo skin.
    constexpr float tintScale = 8.0f;
    return MyGUI::Colour(std::min(1.0f, colour.red * tintScale),
                         std::min(1.0f, colour.green * tintScale),
                         std::min(1.0f, colour.blue * tintScale),
                         colour.alpha);
}

class StbMyGuiImageLoader final : public MyGUI::OpenGL3ImageLoader {
  public:
    void* loadImage(int& width,
                    int& height,
                    MyGUI::PixelFormat& format,
                    const std::string& filename) override {
        width = height = 0;
        format = MyGUI::PixelFormat::Unknow;
        try {
            std::filesystem::path path = std::filesystem::u8path(filename);
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error)) {
                const auto resolved =
                    MyGUI::OpenGL3DataManager::getInstance().getDataPath(filename);
                if (resolved.empty()) {
                    return nullptr;
                }
                path = std::filesystem::u8path(resolved);
            }

            std::ifstream input(path, std::ios::binary | std::ios::ate);
            const auto position = input.tellg();
            if (!input || position <= 0) {
                return nullptr;
            }
            const auto length = static_cast<std::streamoff>(position);
            if (static_cast<std::uintmax_t>(length) > kMaxUiImageBytes) {
                return nullptr;
            }
            std::vector<stbi_uc> encoded(static_cast<std::size_t>(length));
            input.seekg(0, std::ios::beg);
            input.read(reinterpret_cast<char*>(encoded.data()),
                       static_cast<std::streamsize>(encoded.size()));
            if (!input) {
                return nullptr;
            }

            int channels = 0;
            stbi_uc* decoded = stbi_load_from_memory(encoded.data(),
                                                     static_cast<int>(encoded.size()),
                                                     &width,
                                                     &height,
                                                     &channels,
                                                     STBI_rgb_alpha);
            if (!decoded) {
                width = height = 0;
                return nullptr;
            }
            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> image(decoded, stbi_image_free);
            if (width <= 0 || height <= 0 || width > 4096 || height > 4096) {
                width = height = 0;
                return nullptr;
            }
            const auto count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
            if (count > std::numeric_limits<std::size_t>::max() / 4) {
                width = height = 0;
                return nullptr;
            }
            std::unique_ptr<unsigned char[]> bgra(new (std::nothrow) unsigned char[count * 4]);
            if (!bgra) {
                width = height = 0;
                return nullptr;
            }
            // MyGUI's OpenGL3 texture backend uploads R8G8B8A8 as GL_BGRA.
            // Convert stb's RGBA output to that expected byte order explicitly.
            for (std::size_t i = 0; i < count; ++i) {
                bgra[i * 4 + 0] = decoded[i * 4 + 2];
                bgra[i * 4 + 1] = decoded[i * 4 + 1];
                bgra[i * 4 + 2] = decoded[i * 4 + 0];
                bgra[i * 4 + 3] = decoded[i * 4 + 3];
            }
            format = MyGUI::PixelFormat::R8G8B8A8;
            return bgra.release();
        } catch (const std::exception&) {
            width = height = 0;
            format = MyGUI::PixelFormat::Unknow;
            return nullptr;
        }
    }

    void saveImage(int, int, MyGUI::PixelFormat, void*, const std::filesystem::path&) override {
        // The editor only reads its immutable UI atlases; image saving is not used.
    }
};

class MyGuiEditorApp {
  public:
    MyGuiEditorApp(SDL_Window* window,
                   Renderer& renderer,
                   MyGUI::Gui& gui,
                   MyGUI::OpenGL3Platform& platform,
                   bool smokeTest)
        : window_(window), renderer_(renderer), gui_(gui), platform_(platform),
          smokeTest_(smokeTest) {
        createMeshes();
        createStarterScene();
        history_ = std::make_unique<EditorHistory>(world_, selected_);
        gridSettings_ = editorSettings_.grid;
        scrollZoomSpeed_ = editorSettings_.scrollZoomSpeed;
        showGameColliders_ = editorSettings_.alwaysShowColliders;
        renderer_.gpuInstancing = editorSettings_.gpuInstancing;
        createWidgets();
        editorMode_ = smokeTest_;
        if (smokeTest_) {
            launcherScreen_->setVisible(false);
            editorScreen_->setVisible(true);
            status_ = "MyGUI smoke test";
        }
        updateStatus();
    }

    bool run() {
        bool running = true;
        unsigned renderedFrames = 0;
        auto lastDirtyCheck = std::chrono::steady_clock::now();
        auto lastAutosave = lastDirtyCheck;
        auto lastHierarchyCheck = std::chrono::steady_clock::time_point{};
        Uint64 lastSimulationTick = SDL_GetTicksNS();
        int previousWidth = 0, previousHeight = 0;

        while (running) {
            const Uint64 frameStart = SDL_GetTicksNS();
            const float frameSeconds =
                std::clamp(static_cast<float>(frameStart - lastSimulationTick) * 1e-9f, 0.0f, .25f);
            lastSimulationTick = frameStart;
            int windowWidth = 1, windowHeight = 1, pixelWidth = 1, pixelHeight = 1;
            SDL_GetWindowSize(window_, &windowWidth, &windowHeight);
            SDL_GetWindowSizeInPixels(window_, &pixelWidth, &pixelHeight);
            windowWidth = std::max(1, windowWidth);
            windowHeight = std::max(1, windowHeight);
            pixelWidth = std::max(1, pixelWidth);
            pixelHeight = std::max(1, pixelHeight);
            if (windowWidth != previousWidth || windowHeight != previousHeight) {
                previousWidth = windowWidth;
                previousHeight = windowHeight;
                platform_.getRenderManagerPtr()->setViewSize(windowWidth, windowHeight);
                layout(windowWidth, windowHeight);
            }

            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                const bool bindingCaptured = captureInputBinding(event);
                auto& runtimeInput = playRuntime_.input();
                const bool gameTarget =
                    panelVisible_[6] && centerTabs_ && centerTabs_->getIndexSelected() == 1;
                if (playRuntime_.active()) {
                    if (event.type == SDL_EVENT_MOUSE_MOTION) {
                        runtimeInput.mouseEnabled =
                            runtimeInput.mouseLocked ||
                            (gameTarget && gameRect_.contains(event.motion.x, event.motion.y));
                    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                               event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
                        runtimeInput.mouseEnabled =
                            runtimeInput.mouseLocked ||
                            (gameTarget && gameRect_.contains(event.button.x, event.button.y));
                    } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
                        runtimeInput.mouseEnabled =
                            runtimeInput.mouseLocked ||
                            (gameTarget &&
                             gameRect_.contains(event.wheel.mouse_x, event.wheel.mouse_y));
                    }
                    runtimeInput.event(event);
                }
                const bool gameplayMouseEvent = event.type == SDL_EVENT_MOUSE_MOTION ||
                                                event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                                                event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                                                event.type == SDL_EVENT_MOUSE_WHEEL;
                if (!bindingCaptured &&
                    !(playRuntime_.active() && runtimeInput.mouseLocked && gameplayMouseEvent)) {
                    input_.process(event);
                }
                if (bindingCaptured) {
                    continue;
                }
                switch (event.type) {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    if (requestQuit()) {
                        running = false;
                    }
                    break;
                case SDL_EVENT_KEY_DOWN:
                    handleShortcut(event.key);
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    handleMouseMotion(event.motion);
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    handleMouseDown(event.button);
                    break;
                case SDL_EVENT_MOUSE_BUTTON_UP:
                    handleMouseUp(event.button);
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    handleMouseWheel(event.wheel);
                    break;
                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    sceneClick_ = sceneOrbit_ = scenePan_ = sceneOrientation_ = false;
                    finishTransformDrag();
                    hierarchyDragCandidate_ = hierarchyDragActive_ = false;
                    hierarchyDragSource_ = {};
                    break;
                default:
                    break;
                }
            }
            if (playRuntime_.active()) {
                auto& runtimeInput = playRuntime_.input();
                const bool gameTarget =
                    panelVisible_[6] && centerTabs_ && centerTabs_->getIndexSelected() == 1;
                float mouseX = 0, mouseY = 0;
                SDL_GetMouseState(&mouseX, &mouseY);
                runtimeInput.mouseEnabled =
                    runtimeInput.mouseLocked || (gameTarget && gameRect_.contains(mouseX, mouseY));
            }
            SDL_HideCursor();
            if (!running) {
                break;
            }

            pollProjectDialog();
            pollGameExportPicker();
            pollGameExportJob();
            pollGameExportSettings();
            pollScriptCheck();
            if (hierarchyRefreshPending_) {
                rebuildHierarchy();
            }
            if (inspectorSectionRefreshPending_) {
                inspectorSectionRefreshPending_ = false;
                refreshInspector(true);
            } else if (inspectorNeedsRefresh_) {
                refreshInspector(false);
            }
            if (layerCollisionRefreshPending_) {
                layerCollisionRefreshPending_ = false;
                refreshLayerCollisionMatrix();
            }
            renderer_.gpuInstancing = editorSettings_.gpuInstancing;
            renderer_.beginFrame();
            const auto now = std::chrono::steady_clock::now();
            if (editorMode_ && playRuntime_.active()) {
                pollRuntimeLevelTransition();
                Terrains::update(world_, assets_);
                auto& runtimeInput = playRuntime_.input();
                const bool mousePressed = runtimeInput.mousePressed[SDL_BUTTON_LEFT];
                const bool mouseReleased = runtimeInput.mouseReleased[SDL_BUTTON_LEFT];
                playRuntime_.step(world_, frameSeconds);
                if (playRuntime_.playing()) {
                    float u = -1, v = -1;
                    if (runtimeInput.mouseLocked) {
                        u = v = .5f;
                    } else if (gameRect_.width > 0 && gameRect_.height > 0) {
                        float mouseX = 0, mouseY = 0;
                        SDL_GetMouseState(&mouseX, &mouseY);
                        u = (mouseX - gameRect_.x) / gameRect_.width;
                        v = (mouseY - gameRect_.y) / gameRect_.height;
                    }
                    const bool gameVisible =
                        panelVisible_[6] && centerTabs_ && centerTabs_->getIndexSelected() == 1;
                    playRuntime_.scripting().postMouse(
                        scriptMousePick(world_,
                                        playRuntime_.physics(),
                                        u,
                                        v,
                                        gameVisible && runtimeInput.enabled &&
                                            runtimeInput.mouseEnabled),
                        mousePressed,
                        mouseReleased);
                }
                renderer_.updateSkyboxFades(world_, playRuntime_.playing() ? frameSeconds : 0.0f);
                hierarchyDirty_ = true;
                const auto& runtimeError = playRuntime_.error();
                if (!runtimeError.empty() && runtimeError != reportedRuntimeError_) {
                    reportedRuntimeError_ = runtimeError;
                    updatePlaybackControls();
                    setStatus(runtimeError);
                }
            } else if (editorMode_ && levels_) {
                pollLevelTransition();
                if (now - lastDirtyCheck >= std::chrono::milliseconds(250)) {
                    lastDirtyCheck = now;
                    dirty_ = projectDirty();
                    updateWindowTitle();
                }
                if (editorSettings_.autosaveSeconds > 0 && dirty_ && !currentProject_.empty() &&
                    !scriptDirty_ && !projectDialog_.pending() && !importPending_ &&
                    !saveAsPending_ && !levels_->busy() &&
                    now - lastAutosave >= std::chrono::seconds(editorSettings_.autosaveSeconds)) {
                    lastAutosave = now;
                    saveProject();
                }
            }
            if (editorMode_ && now - lastHierarchyCheck >= std::chrono::milliseconds(350)) {
                lastHierarchyCheck = now;
                if (hierarchyDirty_) {
                    rebuildHierarchy();
                }
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, pixelWidth, pixelHeight);
            glDisable(GL_SCISSOR_TEST);
            glClearColor(.035f, .045f, .065f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            if (editorMode_) {
                drawScene(windowWidth, windowHeight, pixelWidth, pixelHeight);
                drawGame(windowWidth, windowHeight, pixelWidth, pixelHeight);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, pixelWidth, pixelHeight);
            glDisable(GL_SCISSOR_TEST);
            platform_.getRenderManagerPtr()->drawOneFrame();
            SDL_GL_SwapWindow(window_);

            ++renderedFrames;
            if (smokeTest_ && renderedFrames >= 120) {
                SDL_Log("MyGUI smoke test rendered %u frames", renderedFrames);
                running = false;
            }
            // MyGUI/editor mode is intentionally capped when idle. It does not
            // run the gameplay simulation or require the ImGui frame loop.
            const Uint64 elapsed = SDL_GetTicksNS() - frameStart;
            constexpr Uint64 frameBudget = 1000000000ull / 60;
            if (elapsed < frameBudget) {
                SDL_DelayNS(frameBudget - elapsed);
            }
        }
        return !smokeTest_ || renderedFrames >= 120;
    }

  private:
    SDL_Window* window_ = nullptr;
    Renderer& renderer_;
    MyGUI::Gui& gui_;
    MyGUI::OpenGL3Platform& platform_;
    bool smokeTest_ = false;
    bool editorMode_ = false;

    enum class SceneTransformTool { Move, Rotate, Scale };
    struct ScreenPoint {
        float x = 0;
        float y = 0;
        bool valid = false;
    };
    struct OrientationEndpoint {
        int axis = 0;
        int sign = 1;
        float depth = 0;
        ScreenPoint screen;
    };
    struct OrientationGizmo {
        UiRect rect;
        float centerX = 0;
        float centerY = 0;
        float radius = 0;
        std::array<OrientationEndpoint, 6> endpoints{};
        bool valid = false;
    };
    struct TransformGizmo {
        Vec3 pivot{};
        float length = 0;
        std::array<Vec3, 3> axes{};
        bool valid = false;
    };
    struct PivotMeshBounds {
        Vec3 low{}, high{};
        bool valid = false;
    };
    enum class InspectorField {
        Position,
        Rotation,
        Scale,
        Name,
        ObjectEnabled,
        StaticToggle,
        ColliderSize,
        ColliderCenter,
        ColliderFriction,
        ColliderBounce,
        ColliderRadius,
        ColliderHeight,
        RigidbodyMass,
        RigidbodyDrag,
        CameraFov,
        CameraNear,
        CameraFar,
        MeshSpecular,
        LightIntensity,
        LightRange,
        LightInnerAngle,
        LightOuterAngle,
        AudioVolume,
        AudioPitch,
        AudioDistance,
        AudioBlend,
        MeshColor,
        MeshCastShadow,
        MeshCheckerboard,
        ColliderShape,
        ColliderTrigger,
        RigidbodyGravity,
        RigidbodyKinematic,
        CameraActive,
        CameraOrthographic,
        LightColor,
        LightEnabled,
        LightShadows,
        AudioLooping,
        AudioMuted,
        Tag,
        Layer,
        AddComponent
    };
    struct LayerCollisionBinding {
        int row = 0;
        int column = 0;
    };
    enum class InspectorSection : std::size_t {
        Transform,
        MeshRenderer,
        Collider,
        RigidBody,
        Camera,
        Light,
        AudioSource,
        LuauScript,
        Terrain,
        Count
    };
    struct InspectorBinding {
        Entity entity{};
        InspectorField field = InspectorField::Position;
        int axis = 0;
    };
    enum class ComponentChoice {
        MeshRenderer,
        Collider,
        RigidBody,
        Camera,
        DirectionalLight,
        PointLight,
        SpotLight,
        AudioSource,
        AudioListener,
        ParticleSystem,
        LuauScript,
        Terrain,
        Skybox,
        Fog,
        River,
        Water,
        CloudSystem,
        LightShafts,
        Laser,
        Raycast,
        CharacterController,
        FPSCamera,
        TPSCamera,
        Timer,
        Wind,
        Vehicle,
        Decal,
        CameraEffects,
        Animator,
        Animation,
        NavMeshAgent,
        NavMeshObstacle,
        BoneAttachment,
        Recoil
    };

    World world_;
    ProjectIO::Meshes meshes_{};
    OrbitCamera camera_;
    GridSettings gridSettings_;
    EditorSettings editorSettings_;
    AssetManager assets_;
    TagSettings tagSettings_;
    LayerSettings layerSettings_;
    ObjectClipboard clipboard_;
    std::unique_ptr<LevelSystem> levels_;
    QtPlayMode playRuntime_;
    GameExport::Settings gameExportSettings_;
    std::filesystem::path exportSettingsRoot_, exportPickerRoot_, exportJobRoot_;
    std::vector<std::string> exportSceneRows_;
    std::string exportStatus_, exportError_;
    std::chrono::steady_clock::time_point exportSettingsEditedAt_{};
    int exportPickerKind_ = 0;
    bool exportSettingsDirty_ = false, ignoreExportSettingsChange_ = false;
    InputBindings::Bindings inputBindings_;
    std::vector<std::string> inputBindingRows_;
    std::string selectedInputBinding_, waitingInputBinding_, reportedRuntimeError_;
    int waitingInputSlot_ = 0;
    std::unique_ptr<EditorHistory> history_;
    RecentProjects recent_;
    ProjectDialog projectDialog_;
    ProjectDialog exportPicker_;
    MyGuiInputBridge input_;
    Entity selected_{}, playEditSelection_{};
    std::string currentProject_, reservedSource_, savedProjectState_, status_;
    std::string selectedAsset_, currentFolder_;
    std::string scriptPath_, scriptSaved_, scriptStatus_;
    bool scriptDirty_ = false, ignoreScriptChange_ = false;
    std::uint64_t scriptRevision_ = 0;
    std::future<std::pair<std::uint64_t, std::vector<LuauRuntime::Diagnostic>>> scriptCheck_;
    std::future<std::string> exportJob_;
    std::vector<std::string> scriptRows_;
    bool dirty_ = false, hierarchyDirty_ = true, inspectorNeedsRefresh_ = true,
         hierarchyRefreshPending_ = false, inspectorSectionRefreshPending_ = false,
         layerCollisionRefreshPending_ = false, ignoreHierarchyChange_ = false,
         ignoreRecentChange_ = false, ignoreInspectorChange_ = false, importPending_ = false,
         saveAsPending_ = false;
    bool sceneClick_ = false, sceneOrbit_ = false, scenePan_ = false;
    bool sceneOrientation_ = false, transformDragging_ = false, transformDragChanged_ = false;
    bool centerPivot_ = false;
    bool hierarchyRootCollapsed_ = false, hierarchyDragActive_ = false;
    SceneTransformTool transformTool_ = SceneTransformTool::Move;
    std::map<std::string, PivotMeshBounds> pivotModelBounds_;
    std::filesystem::path pivotBoundsRoot_;
    unsigned pivotBoundsRevision_ = 0;
    int transformDragAxis_ = -1;
    float orientationPressX_ = 0, orientationPressY_ = 0;
    float transformDragStartParameter_ = 0, transformDragLastDelta_ = 0;
    float transformDragLength_ = 0;
    Entity transformDragEntity_{};
    Vec3 transformDragPivot_{}, transformDragAxisVector_{}, transformDragStartVector_{};
    ScreenPoint transformDragScreenOrigin_{}, transformDragScreenEnd_{};
    Transform transformDragStart_{};
    bool levelDialogRename_ = false;
    bool showGameColliders_ = false, showLayerSettings_ = false;
    std::array<bool, 7> panelVisible_{{true, true, true, false, true, true, true}};
    float pressX_ = 0, pressY_ = 0, hierarchyDragX_ = 0, hierarchyDragY_ = 0;
    Entity hierarchyDragSource_{}, hierarchyContextEntity_{};
    bool hierarchyDragCandidate_ = false;
    bool hierarchyContextIsRoot_ = false, hierarchyContextIsEmpty_ = false;
    float scrollZoomSpeed_ = 1.0f;
    int addComponentSelection_ = 0;
    int selectedTagIndex_ = 0, selectedLayerIndex_ = 0;
    bool ignoreSettingsChange_ = false, ignoreInputSettingsChange_ = false;
    std::vector<Entity> hierarchyRows_;
    std::vector<Entity> hierarchyCollapsedNodes_;
    std::vector<unsigned> hierarchyDepths_;
    std::vector<bool> hierarchyHasChildren_;
    std::array<bool, static_cast<std::size_t>(InspectorSection::Count)> inspectorSectionExpanded_{
        {true, true, true, true, true, true, true, true, true}};
    std::vector<std::string> assetRows_;
    std::vector<bool> assetDirectoryRows_;
    std::vector<std::string> consoleLines_;
    std::vector<MyGUI::Widget*> inspectorWidgets_;
    std::size_t recentSelection_ = 0;
    UiRect sceneRect_, gameRect_;

    MyGUI::Widget* launcherScreen_ = nullptr;
    MyGUI::Widget* editorScreen_ = nullptr;
    MyGUI::Widget* launcherBackdrop_ = nullptr;
    MyGUI::TextBox* launcherTitle_ = nullptr;
    MyGUI::TextBox* launcherSubtitle_ = nullptr;
    MyGUI::Button* newProjectButton_ = nullptr;
    MyGUI::Button* openProjectButton_ = nullptr;
    MyGUI::Button* openRecentButton_ = nullptr;
    MyGUI::ListBox* recentList_ = nullptr;
    MyGUI::TextBox* launcherStatus_ = nullptr;

    MyGUI::MenuBar* menuBar_ = nullptr;
    MyGUI::MenuControl* recentMenu_ = nullptr;
    MyGUI::MenuControl* levelsMenu_ = nullptr;
    MyGUI::MenuControl* windowsMenu_ = nullptr;
    MyGUI::PopupMenu* hierarchyContextMenu_ = nullptr;
    std::array<MyGUI::MenuItem*, 7> windowsMenuItems_{};
    MyGUI::MenuItem* gameCollidersMenuItem_ = nullptr;
    MyGUI::Widget* projectSettingsPanel_ = nullptr;
    MyGUI::Widget* tagSettingsPanel_ = nullptr;
    MyGUI::Widget* layerSettingsPanel_ = nullptr;
    MyGUI::TextBox* projectSettingsTitle_ = nullptr;
    MyGUI::Button* tagsPageButton_ = nullptr;
    MyGUI::Button* layersPageButton_ = nullptr;
    MyGUI::Button* projectSettingsCloseButton_ = nullptr;
    MyGUI::ListBox* tagSettingsList_ = nullptr;
    MyGUI::EditBox* tagNameEdit_ = nullptr;
    MyGUI::Button* addTagButton_ = nullptr;
    MyGUI::Button* renameTagButton_ = nullptr;
    MyGUI::Button* deleteTagButton_ = nullptr;
    MyGUI::ListBox* layerSettingsList_ = nullptr;
    MyGUI::EditBox* layerNameEdit_ = nullptr;
    MyGUI::Button* addLayerButton_ = nullptr;
    MyGUI::Button* deleteLayerButton_ = nullptr;
    MyGUI::TextBox* layerCollisionTitle_ = nullptr;
    MyGUI::TextBox* layerCollisionHint_ = nullptr;
    MyGUI::ScrollView* layerCollisionMatrixScroll_ = nullptr;
    std::vector<MyGUI::Widget*> layerCollisionWidgets_;
    MyGUI::Widget* inputSettingsPanel_ = nullptr;
    MyGUI::TextBox* inputSettingsTitle_ = nullptr;
    MyGUI::ListBox* inputBindingsList_ = nullptr;
    MyGUI::EditBox* inputBindingNameEdit_ = nullptr;
    MyGUI::Button* inputBindingAddButton_ = nullptr;
    MyGUI::Button* inputBindingRenameButton_ = nullptr;
    MyGUI::Button* inputBindingRemoveButton_ = nullptr;
    std::array<MyGUI::Button*, 3> inputBindingCaptureButtons_{};
    MyGUI::Button* inputBindingClearButton_ = nullptr;
    MyGUI::Button* inputSettingsCloseButton_ = nullptr;
    MyGUI::TextBox* inputSettingsHint_ = nullptr;
    MyGUI::Widget* editorSettingsPanel_ = nullptr;
    MyGUI::TextBox* editorSettingsTitle_ = nullptr;
    MyGUI::Button* editorSettingsCloseButton_ = nullptr;
    MyGUI::Button* gridVisibleButton_ = nullptr;
    MyGUI::Button* gameCollidersButton_ = nullptr;
    MyGUI::Button* instancingButton_ = nullptr;
    MyGUI::ComboBox* gridPlaneCombo_ = nullptr;
    MyGUI::EditBox* gridCellsEdit_ = nullptr;
    MyGUI::EditBox* gridSpacingEdit_ = nullptr;
    std::array<MyGUI::EditBox*, 3> gridPositionEdits_{};
    std::array<MyGUI::EditBox*, 3> gridColorEdits_{};
    MyGUI::EditBox* scrollZoomSpeedEdit_ = nullptr;
    MyGUI::EditBox* autosaveSecondsEdit_ = nullptr;
    MyGUI::Button* applyEditorSettingsButton_ = nullptr;
    MyGUI::TextBox* editorSettingsHint_ = nullptr;
    MyGUI::Widget* gameExportPanel_ = nullptr;
    MyGUI::TextBox* gameExportTitle_ = nullptr;
    MyGUI::EditBox* exportNameEdit_ = nullptr;
    MyGUI::EditBox* exportCompanyEdit_ = nullptr;
    MyGUI::EditBox* exportVersionEdit_ = nullptr;
    MyGUI::EditBox* exportDescriptionEdit_ = nullptr;
    MyGUI::EditBox* exportCopyrightEdit_ = nullptr;
    MyGUI::ComboBox* exportSceneCombo_ = nullptr;
    MyGUI::EditBox* exportIconEdit_ = nullptr;
    MyGUI::EditBox* exportOutputEdit_ = nullptr;
    MyGUI::EditBox* exportPlayerEdit_ = nullptr;
    MyGUI::EditBox* exportChunkEdit_ = nullptr;
    MyGUI::Button* exportIconBrowseButton_ = nullptr;
    MyGUI::Button* exportOutputBrowseButton_ = nullptr;
    MyGUI::Button* exportPlayerBrowseButton_ = nullptr;
    MyGUI::Button* exportDebugButton_ = nullptr;
    MyGUI::Button* exportStartButton_ = nullptr;
    MyGUI::Button* exportCloseButton_ = nullptr;
    MyGUI::TextBox* exportStatusLabel_ = nullptr;
    MyGUI::Widget* toolbar_ = nullptr;
    MyGUI::Widget* hierarchyPanel_ = nullptr;
    MyGUI::Widget* inspectorPanel_ = nullptr;
    MyGUI::Widget* scenePanel_ = nullptr;
    MyGUI::Widget* footer_ = nullptr;
    MyGUI::TextBox* hierarchyTitle_ = nullptr;
    MyGUI::TextBox* inspectorTitle_ = nullptr;
    MyGUI::TextBox* sceneHint_ = nullptr;
    std::array<MyGUI::TextBox*, 3> orientationLabels_{};
    MyGUI::TextBox* orientationModeLabel_ = nullptr;
    MyGUI::TextBox* footerStatus_ = nullptr;
    MyGUI::Button* playButton_ = nullptr;
    MyGUI::ComboBox* transformToolCombo_ = nullptr;
    MyGUI::ComboBox* transformPivotCombo_ = nullptr;
    MyGUI::TextBox* transformPivotLabel_ = nullptr;
    MyGUI::Button* pauseButton_ = nullptr;
    MyGUI::Button* stopButton_ = nullptr;
    MyGUI::Widget* levelDialogOverlay_ = nullptr;
    MyGUI::Widget* levelDialogPanel_ = nullptr;
    MyGUI::TextBox* levelDialogTitle_ = nullptr;
    MyGUI::TextBox* levelDialogHint_ = nullptr;
    MyGUI::EditBox* levelNameEdit_ = nullptr;
    MyGUI::Button* levelDialogSubmitButton_ = nullptr;
    MyGUI::Button* levelDialogCancelButton_ = nullptr;
    MyGUI::ListBox* hierarchyList_ = nullptr;
    MyGUI::ScrollView* inspectorScroll_ = nullptr;
    MyGUI::EditBox* inspectorNameEdit_ = nullptr;
    MyGUI::ComboBox* componentCombo_ = nullptr;
    MyGUI::TabControl* centerTabs_ = nullptr;
    MyGUI::TabItem* sceneTab_ = nullptr;
    MyGUI::TabItem* gameTab_ = nullptr;
    MyGUI::TabControl* bottomTabs_ = nullptr;
    MyGUI::TabItem* scriptTab_ = nullptr;
    MyGUI::TabItem* assetsTab_ = nullptr;
    MyGUI::TabItem* consoleTab_ = nullptr;
    MyGUI::TextBox* assetPathLabel_ = nullptr;
    MyGUI::TextBox* assetDetailsLabel_ = nullptr;
    MyGUI::ListBox* assetList_ = nullptr;
    MyGUI::ListBox* scriptList_ = nullptr;
    MyGUI::EditBox* scriptSource_ = nullptr;
    MyGUI::EditBox* scriptFind_ = nullptr;
    MyGUI::TextBox* scriptPathLabel_ = nullptr;
    MyGUI::TextBox* scriptDiagnostics_ = nullptr;
    MyGUI::Button* scriptSaveButton_ = nullptr;
    MyGUI::Button* scriptCheckButton_ = nullptr;
    MyGUI::Button* scriptNewButton_ = nullptr;
    MyGUI::Button* scriptAttachButton_ = nullptr;
    MyGUI::Button* scriptFindButton_ = nullptr;
    MyGUI::ListBox* consoleList_ = nullptr;
    MyGUI::TextBox* gameHint_ = nullptr;
    MyGUI::Button* assetImportButton_ = nullptr;
    MyGUI::Button* assetRefreshButton_ = nullptr;
    MyGUI::Button* assetFolderButton_ = nullptr;
    MyGUI::Button* consoleClearButton_ = nullptr;

    void createMeshes() {
        meshes_[0] = renderer_.createMesh(makeGrid(32, 1.0f));
        meshes_[1] = renderer_.createMesh(makePlane(16.0f, 16.0f));
        meshes_[2] = renderer_.createMesh(makeBox({1, 1, 1}));
        meshes_[3] = renderer_.createMesh(makeSphere(.5f));
        meshes_[4] = renderer_.createMesh(makeCapsule(.5f, 1.0f));
        meshes_[5] = renderer_.createMesh(makeCone(.5f, 1.0f));
    }

    void createStarterScene() {
        const Entity sun = world_.create();
        world_.add(sun, ObjectName{"Directional Light"});
        Transform lightPose;
        lightPose.rotation = rotationFromEuler({-55, -30, 0});
        world_.add(sun, lightPose);
        world_.add(sun, DirectionalLight{});

        const Entity ground = world_.create();
        world_.add(ground, ObjectName{"Ground"});
        world_.add(ground, Transform{});
        MeshRenderer groundMesh{meshes_[1], {.64f, .67f, .72f}};
        groundMesh.checkerboard = true;
        world_.add(ground, groundMesh);

        selected_ = addCubeEntity({0, 1, 0});
        syncHierarchySelection(world_, selected_);
        updateHierarchy(world_);
    }

    Entity addCubeEntity(Vec3 position) {
        const Entity cube = world_.create();
        world_.add(cube, ObjectName{"Cube"});
        world_.add(cube, Transform{position});
        world_.add(cube, MeshRenderer{meshes_[2], {1, 1, 1}});
        Collider collider;
        collider.size = {1, 1, 1};
        world_.add(cube, collider);
        return cube;
    }

    template <class T>
    T* widget(MyGUI::Widget* parent,
              const char* skin,
              int x,
              int y,
              int width,
              int height,
              const char* name = nullptr) {
        return parent->createWidget<T>(
            skin, MyGUI::IntCoord(x, y, width, height), MyGUI::Align::Default, name ? name : "");
    }

    MyGUI::TextBox* label(MyGUI::Widget* parent,
                          const char* text,
                          int x,
                          int y,
                          int width,
                          int height,
                          MyGUI::Colour colour = MyGUI::Colour(.86f, .90f, .96f, 1),
                          MyGUI::Align align = MyGUI::Align::Left | MyGUI::Align::VCenter) {
        auto* result = widget<MyGUI::TextBox>(parent, "TextBox", x, y, width, height);
        result->setCaption(text);
        result->setFontName(kFontName);
        result->setTextColour(colour);
        result->setTextAlign(align);
        return result;
    }

    MyGUI::Widget* panel(MyGUI::Widget* parent,
                         int x,
                         int y,
                         int width,
                         int height,
                         MyGUI::Colour colour = MyGUI::Colour(.055f, .07f, .10f, .98f)) {
        auto* result = widget<MyGUI::Widget>(parent, "PanelSkin", x, y, width, height);
        result->setColour(darkThemePanelTint(colour));
        return result;
    }

    MyGUI::Button*
    button(MyGUI::Widget* parent, const char* caption, int x, int y, int width, int height) {
        auto* result = widget<MyGUI::Button>(parent, "Button", x, y, width, height);
        result->setCaption(caption);
        result->setFontName(kFontName);
        result->setTextColour(MyGUI::Colour(.90f, .94f, 1.0f, 1));
        return result;
    }

    MyGUI::MenuItem* menuAction(MyGUI::MenuControl* menu,
                                const char* caption,
                                const char* id,
                                const std::string& data = {}) {
        auto* item = menu->addItem(caption, MyGUI::MenuItemType::Normal, id, MyGUI::Any(data));
        item->setFontName(kFontName);
        return item;
    }

    MyGUI::MenuControl* submenu(MyGUI::MenuControl* menu, const char* caption) {
        auto* item = menu->addItem(caption, MyGUI::MenuItemType::Popup);
        item->setFontName(kFontName);
        auto* child = item->createItemChildT<MyGUI::MenuControl>();
        return child;
    }

    void addHierarchyCreateItems(MyGUI::MenuControl* menu) {
        const auto add = [this](MyGUI::MenuControl* target, const char* caption, int type) {
            menuAction(target, caption, "hierarchy.create.object", std::to_string(type));
        };
        auto* audio = submenu(menu, "Audio");
        add(audio, "Audio Source", 6);
        auto* cameras = submenu(menu, "Cameras");
        add(cameras, "Camera", 5);
        add(cameras, "FPS Camera", 13);
        add(cameras, "TPS Camera", 24);
        add(menu, "Character Controller", 12);
        add(menu, "Empty GameObject", 0);
        auto* environment = submenu(menu, "Environment");
        add(environment, "Clouds", 19);
        add(environment, "Fog", 20);
        add(environment, "River", 21);
        add(environment, "Skybox", 11);
        add(environment, "Terrain", 18);
        add(environment, "Water", 23);
        add(menu, "Laser", 16);
        auto* lights = submenu(menu, "Lights");
        add(lights, "Directional Light", 7);
        add(lights, "Point Light", 8);
        add(lights, "Spot Light", 9);
        add(menu, "Light Shafts", 17);
        add(menu, "Particles", 15);
        add(menu, "Raycast", 14);
        auto* shapes = submenu(menu, "Shape");
        add(shapes, "Capsule", 1);
        add(shapes, "Cone", 2);
        add(shapes, "Cube", 3);
        add(shapes, "Plane", 10);
        add(shapes, "Sphere", 4);
        add(menu, "Vehicle", 22);
    }

    void buildMenus() {
        menuBar_->eventMenuCtrlAccept += MyGUI::newDelegate(this, &MyGuiEditorApp::onMenuAccept);
        auto* file = submenu(menuBar_, "File");
        menuAction(file, "New Project...", "project.new");
        menuAction(file, "Open Project...    Ctrl+O", "project.open");
        recentMenu_ = submenu(file, "Open Recent");
        levelsMenu_ = submenu(file, "Open Level");
        file->addItem("", MyGUI::MenuItemType::Separator);
        menuAction(file, "Save Project    Ctrl+S", "project.save");
        menuAction(file, "Save Project As...", "project.saveAs");
        menuAction(file, "Save Level", "project.saveLevel");
        menuAction(file, "New Level...", "project.newLevel");
        menuAction(file, "Export Game...", "project.exportGame");
        file->addItem("", MyGUI::MenuItemType::Separator);
        menuAction(file, "Quit", "app.quit");

        auto* project = submenu(menuBar_, "Project");
        menuAction(project, "Backup...", "project.backup");
        menuAction(project, "Tags...", "project.tags");
        menuAction(project, "Layers...", "project.layers");
        menuAction(project, "Input Settings...", "project.inputSettings");

        auto* edit = submenu(menuBar_, "Edit");
        menuAction(edit, "Undo    Ctrl+Z", "edit.undo");
        menuAction(edit, "Redo    Ctrl+Y", "edit.redo");
        edit->addItem("", MyGUI::MenuItemType::Separator);
        menuAction(edit, "Duplicate    Ctrl+D", "edit.duplicate");
        menuAction(edit, "Copy    Ctrl+C", "edit.copy");
        menuAction(edit, "Paste    Ctrl+V", "edit.paste");
        menuAction(edit, "Delete", "edit.delete");

        auto* view = submenu(menuBar_, "View");
        menuAction(view, "Frame All    F", "view.frameAll");

        auto* create = submenu(menuBar_, "Create");
        auto* shape = submenu(create, "Shape");
        menuAction(shape, "Capsule", "create.object", "1");
        menuAction(shape, "Cone", "create.object", "2");
        menuAction(shape, "Cube", "create.object", "3");
        menuAction(shape, "Sphere", "create.object", "4");
        menuAction(shape, "Plane", "create.object", "10");
        auto* cameras = submenu(create, "Cameras");
        menuAction(cameras, "Camera", "create.object", "5");
        menuAction(cameras, "FPS Camera", "create.object", "13");
        menuAction(cameras, "TPS Camera", "create.object", "24");
        auto* audio = submenu(create, "Audio");
        menuAction(audio, "Audio Source", "create.object", "6");
        auto* lights = submenu(create, "Lights");
        menuAction(lights, "Directional Light", "create.object", "7");
        menuAction(lights, "Point Light", "create.object", "8");
        menuAction(lights, "Spot Light", "create.object", "9");
        auto* environment = submenu(create, "Environment");
        menuAction(environment, "Skybox", "create.object", "11");
        menuAction(environment, "Terrain", "create.object", "18");
        menuAction(environment, "Clouds", "create.object", "19");
        menuAction(environment, "Fog", "create.object", "20");
        menuAction(environment, "River", "create.object", "21");
        menuAction(environment, "Water", "create.object", "23");
        menuAction(create, "Empty GameObject", "create.object", "0");
        menuAction(create, "Character Controller", "create.object", "12");
        menuAction(create, "Raycast", "create.object", "14");
        menuAction(create, "Particles", "create.object", "15");
        menuAction(create, "Laser", "create.object", "16");
        menuAction(create, "Light Shafts", "create.object", "17");
        menuAction(create, "Vehicle", "create.object", "22");

        windowsMenu_ = submenu(menuBar_, "Windows");
        static const char* windowNames[]{
            "Hierarchy", "Inspector", "Scene", "Script Editor", "Console", "Project", "Game"};
        for (std::size_t i = 0; i < std::size(windowNames); ++i) {
            windowsMenuItems_[i] =
                menuAction(windowsMenu_, windowNames[i], ("window." + std::to_string(i)).c_str());
            windowsMenuItems_[i]->setItemChecked(panelVisible_[i]);
        }
        windowsMenu_->addItem("", MyGUI::MenuItemType::Separator);
        menuAction(windowsMenu_, "Reset Layout", "window.reset");
        menuAction(windowsMenu_, "Editor Settings...", "editor.settings");

        auto* debug = submenu(menuBar_, "Debug");
        gameCollidersMenuItem_ = menuAction(debug, "Show Game Colliders", "debug.gameColliders");
        gameCollidersMenuItem_->setItemChecked(showGameColliders_);

        auto* help = submenu(menuBar_, "Help");
        menuAction(help, "About LegacyEngine", "help.about");
    }

    void refreshRecentMenu() {
        if (!recentMenu_) {
            return;
        }
        recentMenu_->removeAllItems();
        if (recent_.paths().empty()) {
            auto* empty = menuAction(recentMenu_, "No recent projects", "project.noRecent");
            empty->setEnabled(false);
            return;
        }
        for (const auto& path : recent_.paths()) {
            const std::string caption =
                std::filesystem::path(path).stem().string() + "   —   " + path;
            menuAction(recentMenu_, caption.c_str(), "project.openRecent", path);
        }
    }

    void createWidgets() {
        launcherScreen_ = gui_.createWidget<MyGUI::Widget>(
            "PanelEmpty", MyGUI::IntCoord(0, 0, 1, 1), MyGUI::Align::Stretch, "Main", "Launcher");
        launcherBackdrop_ = widget<MyGUI::Widget>(launcherScreen_, "PanelSkin", 0, 0, 1, 1);
        launcherBackdrop_->setColour(darkThemePanelTint(MyGUI::Colour(.035f, .047f, .071f, 1)));
        launcherTitle_ = label(
            launcherScreen_, "LEGACY ENGINE", 48, 42, 550, 54, MyGUI::Colour(.43f, .72f, 1.0f, 1));
        launcherSubtitle_ = label(launcherScreen_,
                                  "A lightweight MyGUI editor workspace",
                                  50,
                                  96,
                                  610,
                                  34,
                                  MyGUI::Colour(.68f, .74f, .84f, 1));
        newProjectButton_ = button(launcherScreen_, "New Project", 50, 160, 190, 48);
        openProjectButton_ = button(launcherScreen_, "Open Project", 252, 160, 190, 48);
        label(launcherScreen_,
              "RECENT PROJECTS",
              50,
              238,
              390,
              28,
              MyGUI::Colour(.58f, .76f, .98f, 1));
        recentList_ = widget<MyGUI::ListBox>(launcherScreen_, "ListBox", 50, 270, 650, 330);
        recentList_->setItemHeight(27);
        openRecentButton_ = button(launcherScreen_, "Open Selected", 50, 612, 160, 42);
        launcherStatus_ = label(launcherScreen_,
                                "Choose a project to begin.",
                                50,
                                670,
                                720,
                                34,
                                MyGUI::Colour(.75f, .79f, .87f, 1));

        editorScreen_ = gui_.createWidget<MyGUI::Widget>(
            "PanelEmpty", MyGUI::IntCoord(0, 0, 1, 1), MyGUI::Align::Stretch, "Main", "Editor");
        menuBar_ = widget<MyGUI::MenuBar>(editorScreen_, "MenuBar", 0, 0, 1, kMenuHeight);
        toolbar_ = panel(
            editorScreen_, 0, kMenuHeight, 1, kToolbarHeight, MyGUI::Colour(.055f, .071f, .10f, 1));
        hierarchyPanel_ =
            panel(editorScreen_, 0, 0, 1, 1, MyGUI::Colour(.045f, .058f, .082f, .98f));
        inspectorPanel_ =
            panel(editorScreen_, 0, 0, 1, 1, MyGUI::Colour(.045f, .058f, .082f, .98f));
        centerTabs_ =
            widget<MyGUI::TabControl>(editorScreen_, "TabControlViewport_BlackBlue", 0, 0, 1, 1);
        sceneTab_ = centerTabs_->addItem("Scene");
        gameTab_ = centerTabs_->addItem("Game");
        centerTabs_->setButtonAutoWidth(true);
        centerTabs_->setIndexSelected(0);
        scenePanel_ = widget<MyGUI::Widget>(sceneTab_, "PanelEmpty", 0, 0, 1, 1);
        bottomTabs_ = widget<MyGUI::TabControl>(editorScreen_, "TabControl", 0, 0, 1, 1);
        assetsTab_ = bottomTabs_->addItem("Project");
        consoleTab_ = bottomTabs_->addItem("Console");
        scriptTab_ = bottomTabs_->addItem("Script Editor");
        bottomTabs_->setButtonAutoWidth(true);
        bottomTabs_->setIndexSelected(0);
        footer_ =
            panel(editorScreen_, 0, 0, 1, kFooterHeight, MyGUI::Colour(.025f, .034f, .052f, 1));

        playButton_ = button(editorScreen_, ">", 0, 0, 30, 27);
        pauseButton_ = button(editorScreen_, "||", 0, 0, 30, 27);
        stopButton_ = button(editorScreen_, "[]", 0, 0, 30, 27);
        for (auto* playback : {playButton_, pauseButton_, stopButton_}) {
            playback->setTextAlign(MyGUI::Align::Center | MyGUI::Align::VCenter);
        }
        transformPivotLabel_ =
            label(toolbar_, "Pivot", 8, 0, 36, 25, MyGUI::Colour(.75f, .82f, .91f, 1));
        transformPivotCombo_ = widget<MyGUI::ComboBox>(toolbar_, "ComboBox", 46, 0, 82, 25);
        transformPivotCombo_->setFontName(kFontName);
        transformPivotCombo_->setComboModeDrop(true);
        transformPivotCombo_->setMaxListLength(kComboPopupMaxHeight);
        transformPivotCombo_->addItem("Origin");
        transformPivotCombo_->addItem("Center");
        transformPivotCombo_->setIndexSelected(0);
        transformToolCombo_ = widget<MyGUI::ComboBox>(toolbar_, "ComboBox", 132, 0, 82, 25);
        transformToolCombo_->setFontName(kFontName);
        transformToolCombo_->setComboModeDrop(true);
        transformToolCombo_->setMaxListLength(kComboPopupMaxHeight);
        transformToolCombo_->addItem("Move");
        transformToolCombo_->addItem("Rotate");
        transformToolCombo_->addItem("Scale");
        transformToolCombo_->setIndexSelected(0);

        levelDialogOverlay_ = gui_.createWidget<MyGUI::Widget>("PanelSkin",
                                                               MyGUI::IntCoord(0, 0, 1, 1),
                                                               MyGUI::Align::Stretch,
                                                               "Popup",
                                                               "LevelDialogOverlay");
        levelDialogOverlay_->setColour(darkThemePanelTint(MyGUI::Colour(.02f, .03f, .045f, .72f)));
        levelDialogPanel_ =
            panel(levelDialogOverlay_, 0, 0, 380, 170, MyGUI::Colour(.035f, .047f, .071f, 1));
        levelDialogTitle_ = label(
            levelDialogPanel_, "NEW LEVEL", 12, 8, 270, 26, MyGUI::Colour(.58f, .76f, .98f, 1));
        label(levelDialogPanel_, "Level name", 12, 44, 100, 25, MyGUI::Colour(.75f, .82f, .91f, 1));
        levelDialogHint_ = label(levelDialogPanel_,
                                 "Creates a new empty level in this project.",
                                 12,
                                 78,
                                 356,
                                 48,
                                 MyGUI::Colour(.65f, .73f, .84f, 1));
        if (auto* hintText = levelDialogHint_->getSubWidgetText()) {
            hintText->setWordWrap(true);
        }
        levelNameEdit_ = widget<MyGUI::EditBox>(levelDialogPanel_, "EditBox", 112, 44, 250, 25);
        levelNameEdit_->setCaption("New Level");
        levelNameEdit_->setFontName(kFontName);
        levelNameEdit_->setEditStatic(false);
        levelNameEdit_->setMaxTextLength(128);
        levelNameEdit_->eventEditSelectAccept +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onLevelDialogNameAccept);
        levelDialogSubmitButton_ = button(levelDialogPanel_, "Create", 194, 92, 78, 27);
        levelDialogCancelButton_ = button(levelDialogPanel_, "Cancel", 278, 92, 78, 27);
        levelDialogOverlay_->setVisible(false);

        hierarchyTitle_ =
            label(hierarchyPanel_, "HIERARCHY", 8, 5, 180, 24, MyGUI::Colour(.58f, .76f, .98f, 1));
        hierarchyList_ = widget<MyGUI::ListBox>(hierarchyPanel_, "ListBox", 6, 32, 220, 400);
        hierarchyList_->setItemHeight(23);
        inspectorTitle_ =
            label(inspectorPanel_, "INSPECTOR", 8, 5, 180, 24, MyGUI::Colour(.58f, .76f, .98f, 1));
        inspectorScroll_ =
            widget<MyGUI::ScrollView>(inspectorPanel_, "ScrollView", 5, 32, 280, 420);
        inspectorScroll_->setCanvasSize(280, 1);
        sceneHint_ = label(
            scenePanel_,
            "LMB select/drag tool   top-right axes: orbit/align   RMB orbit   MMB pan   Wheel zoom",
            8,
            4,
            560,
            24,
            MyGUI::Colour(.82f, .88f, .96f, 1));
        const MyGUI::Colour axisColours[]{MyGUI::Colour(.93f, .34f, .30f, 1),
                                          MyGUI::Colour(.47f, .82f, .35f, 1),
                                          MyGUI::Colour(.35f, .61f, .95f, 1)};
        for (int axis = 0; axis < 3; ++axis) {
            const char* caption = axis == 0 ? "X" : axis == 1 ? "Y" : "Z";
            orientationLabels_[axis] = label(scenePanel_,
                                             caption,
                                             0,
                                             0,
                                             18,
                                             18,
                                             axisColours[axis],
                                             MyGUI::Align::Center | MyGUI::Align::VCenter);
        }
        orientationModeLabel_ = label(scenePanel_,
                                      "Persp",
                                      0,
                                      0,
                                      50,
                                      18,
                                      MyGUI::Colour(.82f, .87f, .94f, 1),
                                      MyGUI::Align::Center | MyGUI::Align::VCenter);

        assetPathLabel_ =
            label(assetsTab_, "Assets", 8, 3, 360, 23, MyGUI::Colour(.75f, .82f, .91f, 1));
        assetRefreshButton_ = button(assetsTab_, "Refresh", 0, 0, 70, 23);
        assetFolderButton_ = button(assetsTab_, "New Folder", 0, 0, 88, 23);
        assetImportButton_ = button(assetsTab_, "Import...", 0, 0, 76, 23);
        assetList_ = widget<MyGUI::ListBox>(assetsTab_, "ListBox", 8, 32, 480, 170);
        assetList_->setItemHeight(21);
        assetDetailsLabel_ = label(assetsTab_,
                                   "Select an asset to inspect it.",
                                   8,
                                   0,
                                   520,
                                   22,
                                   MyGUI::Colour(.64f, .72f, .82f, 1));

        scriptPathLabel_ =
            label(scriptTab_, "No script open", 8, 4, 300, 23, MyGUI::Colour(.75f, .82f, .91f, 1));
        scriptNewButton_ = button(scriptTab_, "New", 0, 4, 56, 23);
        scriptSaveButton_ = button(scriptTab_, "Save", 0, 4, 56, 23);
        scriptCheckButton_ = button(scriptTab_, "Check", 0, 4, 58, 23);
        scriptAttachButton_ = button(scriptTab_, "Attach", 0, 4, 64, 23);
        scriptFind_ = widget<MyGUI::EditBox>(scriptTab_, "EditBox", 0, 4, 100, 23);
        scriptFind_->setFontName(kFontName);
        scriptFind_->setEditStatic(false);
        scriptFind_->setCaption("");
        scriptFindButton_ = button(scriptTab_, "Find", 0, 4, 48, 23);
        scriptList_ = widget<MyGUI::ListBox>(scriptTab_, "ListBox", 8, 32, 180, 170);
        scriptList_->setItemHeight(20);
        scriptSource_ = widget<MyGUI::EditBox>(scriptTab_, "EditBox", 196, 32, 300, 160);
        scriptSource_->setFontName(kFontName);
        scriptSource_->setEditStatic(false);
        scriptSource_->setEditReadOnly(true);
        scriptSource_->setEditMultiLine(true);
        scriptSource_->setTabPrinting(true);
        scriptSource_->setMaxTextLength(64 * 1024);
        scriptSource_->setVisibleVScroll(true);
        scriptSource_->setVisibleHScroll(true);
        scriptSource_->setCaption("-- Select a Luau script from the list to edit it.");
        scriptDiagnostics_ =
            label(scriptTab_, "No diagnostics", 8, 0, 600, 22, MyGUI::Colour(.66f, .75f, .86f, 1));

        consoleClearButton_ = button(consoleTab_, "Clear", 8, 4, 64, 23);
        consoleList_ = widget<MyGUI::ListBox>(consoleTab_, "ListBox", 8, 32, 480, 170);
        consoleList_->setItemHeight(20);
        gameHint_ = label(gameTab_,
                          "Game view renders through the active scene Camera.",
                          8,
                          4,
                          560,
                          23,
                          MyGUI::Colour(.72f, .79f, .88f, 1));

        footerStatus_ =
            label(editorScreen_, "Ready", 8, 1, 900, 23, MyGUI::Colour(.67f, .75f, .86f, 1));

        projectSettingsPanel_ =
            panel(editorScreen_, 0, 0, 600, 430, MyGUI::Colour(.035f, .047f, .071f, 1));
        projectSettingsTitle_ = label(projectSettingsPanel_,
                                      "PROJECT SETTINGS",
                                      12,
                                      8,
                                      300,
                                      26,
                                      MyGUI::Colour(.58f, .76f, .98f, 1));
        tagsPageButton_ = button(projectSettingsPanel_, "Tags", 12, 38, 70, 25);
        layersPageButton_ = button(projectSettingsPanel_, "Layers", 88, 38, 78, 25);
        projectSettingsCloseButton_ = button(projectSettingsPanel_, "Close", 0, 8, 64, 25);
        tagSettingsPanel_ = widget<MyGUI::Widget>(projectSettingsPanel_, "PanelEmpty", 0, 68, 1, 1);
        tagSettingsList_ = widget<MyGUI::ListBox>(tagSettingsPanel_, "ListBox", 8, 8, 210, 300);
        tagSettingsList_->setItemHeight(23);
        tagNameEdit_ = widget<MyGUI::EditBox>(tagSettingsPanel_, "EditBox", 232, 8, 280, 25);
        tagNameEdit_->setFontName(kFontName);
        tagNameEdit_->setMaxTextLength(64);
        addTagButton_ = button(tagSettingsPanel_, "Add Tag", 232, 42, 86, 25);
        renameTagButton_ = button(tagSettingsPanel_, "Rename", 324, 42, 82, 25);
        deleteTagButton_ = button(tagSettingsPanel_, "Delete", 412, 42, 82, 25);
        label(tagSettingsPanel_,
              "Untagged is built-in. Rename/delete updates objects using that tag.",
              232,
              82,
              330,
              52,
              MyGUI::Colour(.65f, .73f, .84f, 1));

        layerSettingsPanel_ =
            widget<MyGUI::Widget>(projectSettingsPanel_, "PanelEmpty", 0, 68, 1, 1);
        layerSettingsList_ = widget<MyGUI::ListBox>(layerSettingsPanel_, "ListBox", 8, 8, 210, 300);
        layerSettingsList_->setItemHeight(23);
        layerNameEdit_ = widget<MyGUI::EditBox>(layerSettingsPanel_, "EditBox", 232, 8, 280, 25);
        layerNameEdit_->setFontName(kFontName);
        layerNameEdit_->setMaxTextLength(64);
        addLayerButton_ = button(layerSettingsPanel_, "Add", 232, 42, 68, 25);
        deleteLayerButton_ = button(layerSettingsPanel_, "Delete", 304, 42, 82, 25);
        label(layerSettingsPanel_,
              "Objects assigned to a deleted layer become Default.",
              232,
              74,
              360,
              34,
              MyGUI::Colour(.65f, .73f, .84f, 1));
        layerCollisionTitle_ = label(layerSettingsPanel_,
                                     "LAYER COLLISION MATRIX",
                                     232,
                                     118,
                                     360,
                                     24,
                                     MyGUI::Colour(.58f, .76f, .98f, 1));
        layerCollisionHint_ = label(layerSettingsPanel_,
                                    "Checked pairs collide and generate trigger/contact events. "
                                    "Query masks are separate.",
                                    232,
                                    142,
                                    360,
                                    38,
                                    MyGUI::Colour(.65f, .73f, .84f, 1));
        layerCollisionMatrixScroll_ =
            widget<MyGUI::ScrollView>(layerSettingsPanel_, "ScrollView", 232, 182, 360, 220);
        layerCollisionMatrixScroll_->setCanvasAlign(MyGUI::Align::Left | MyGUI::Align::Top);
        layerCollisionMatrixScroll_->setVisibleHScroll(true);
        layerCollisionMatrixScroll_->setVisibleVScroll(true);
        projectSettingsPanel_->setVisible(false);
        tagSettingsPanel_->setVisible(true);
        layerSettingsPanel_->setVisible(false);

        inputSettingsPanel_ =
            panel(editorScreen_, 0, 0, 720, 470, MyGUI::Colour(.035f, .047f, .071f, 1));
        inputSettingsTitle_ = label(inputSettingsPanel_,
                                    "INPUT SETTINGS",
                                    12,
                                    8,
                                    400,
                                    26,
                                    MyGUI::Colour(.58f, .76f, .98f, 1));
        inputSettingsCloseButton_ = button(inputSettingsPanel_, "Close", 0, 8, 64, 25);
        inputBindingsList_ =
            widget<MyGUI::ListBox>(inputSettingsPanel_, "ListBox", 12, 42, 220, 350);
        inputBindingsList_->setItemHeight(23);
        inputBindingNameEdit_ =
            widget<MyGUI::EditBox>(inputSettingsPanel_, "EditBox", 248, 42, 300, 25);
        inputBindingNameEdit_->setFontName(kFontName);
        inputBindingNameEdit_->setMaxTextLength(128);
        inputBindingAddButton_ = button(inputSettingsPanel_, "Add", 248, 76, 68, 25);
        inputBindingRenameButton_ = button(inputSettingsPanel_, "Rename", 320, 76, 82, 25);
        inputBindingRemoveButton_ = button(inputSettingsPanel_, "Remove", 406, 76, 82, 25);
        for (int slot = 0; slot < 3; ++slot) {
            inputBindingCaptureButtons_[std::size_t(slot)] =
                button(inputSettingsPanel_, "", 248, 126 + slot * 38, 300, 28);
        }
        inputBindingClearButton_ =
            button(inputSettingsPanel_, "Clear Selected Slot", 248, 250, 154, 25);
        inputSettingsHint_ = label(
            inputSettingsPanel_,
            "Select a slot to bind. Press a key, mouse button, or gamepad button. Escape cancels.",
            248,
            294,
            430,
            46,
            MyGUI::Colour(.65f, .73f, .84f, 1));
        inputSettingsPanel_->setVisible(false);

        editorSettingsPanel_ =
            panel(editorScreen_, 0, 0, 720, 420, MyGUI::Colour(.035f, .047f, .071f, 1));
        editorSettingsTitle_ = label(editorSettingsPanel_,
                                     "EDITOR SETTINGS",
                                     12,
                                     8,
                                     500,
                                     26,
                                     MyGUI::Colour(.58f, .76f, .98f, 1));
        editorSettingsCloseButton_ = button(editorSettingsPanel_, "Close", 0, 8, 64, 25);
        gridVisibleButton_ = button(editorSettingsPanel_, "Show Grid: On", 12, 42, 145, 26);
        gameCollidersButton_ =
            button(editorSettingsPanel_, "Always Show Colliders: Off", 165, 42, 205, 26);
        instancingButton_ = button(editorSettingsPanel_, "GPU Instancing: On", 378, 42, 160, 26);
        label(
            editorSettingsPanel_, "Grid plane", 12, 82, 90, 24, MyGUI::Colour(.75f, .82f, .91f, 1));
        gridPlaneCombo_ =
            widget<MyGUI::ComboBox>(editorSettingsPanel_, "ComboBox", 120, 82, 150, 25);
        gridPlaneCombo_->setFontName(kFontName);
        gridPlaneCombo_->setComboModeDrop(true);
        gridPlaneCombo_->addItem("XZ");
        gridPlaneCombo_->addItem("XY");
        gridPlaneCombo_->addItem("YZ");
        label(editorSettingsPanel_, "Cells", 300, 82, 64, 24, MyGUI::Colour(.75f, .82f, .91f, 1));
        gridCellsEdit_ = widget<MyGUI::EditBox>(editorSettingsPanel_, "EditBox", 366, 82, 92, 25);
        label(editorSettingsPanel_, "Spacing", 478, 82, 78, 24, MyGUI::Colour(.75f, .82f, .91f, 1));
        gridSpacingEdit_ =
            widget<MyGUI::EditBox>(editorSettingsPanel_, "EditBox", 560, 82, 120, 25);
        std::array<const char*, 3> axisNames{"X", "Y", "Z"};
        for (std::size_t axis = 0; axis < 3; ++axis) {
            const std::string positionLabel = std::string("Position ") + axisNames[axis];
            const std::string colorLabel = std::string("Grid Color ") + axisNames[axis];
            label(editorSettingsPanel_,
                  positionLabel.c_str(),
                  12 + int(axis) * 220,
                  124,
                  96,
                  24,
                  MyGUI::Colour(.75f, .82f, .91f, 1));
            gridPositionEdits_[axis] = widget<MyGUI::EditBox>(
                editorSettingsPanel_, "EditBox", 108 + int(axis) * 220, 124, 110, 25);
            label(editorSettingsPanel_,
                  colorLabel.c_str(),
                  12 + int(axis) * 220,
                  164,
                  96,
                  24,
                  MyGUI::Colour(.75f, .82f, .91f, 1));
            gridColorEdits_[axis] = widget<MyGUI::EditBox>(
                editorSettingsPanel_, "EditBox", 108 + int(axis) * 220, 164, 110, 25);
        }
        label(editorSettingsPanel_,
              "Scroll zoom speed",
              12,
              204,
              140,
              24,
              MyGUI::Colour(.75f, .82f, .91f, 1));
        scrollZoomSpeedEdit_ =
            widget<MyGUI::EditBox>(editorSettingsPanel_, "EditBox", 154, 204, 110, 25);
        label(editorSettingsPanel_,
              "Autosave seconds",
              300,
              204,
              136,
              24,
              MyGUI::Colour(.75f, .82f, .91f, 1));
        autosaveSecondsEdit_ =
            widget<MyGUI::EditBox>(editorSettingsPanel_, "EditBox", 436, 204, 110, 25);
        for (auto* edit :
             {gridCellsEdit_, gridSpacingEdit_, scrollZoomSpeedEdit_, autosaveSecondsEdit_}) {
            edit->setFontName(kFontName);
            edit->setEditStatic(false);
            edit->setMaxTextLength(20);
        }
        for (auto* edit : gridPositionEdits_) {
            edit->setFontName(kFontName);
            edit->setEditStatic(false);
            edit->setMaxTextLength(20);
        }
        for (auto* edit : gridColorEdits_) {
            edit->setFontName(kFontName);
            edit->setEditStatic(false);
            edit->setMaxTextLength(20);
        }
        applyEditorSettingsButton_ = button(editorSettingsPanel_, "Apply", 12, 250, 80, 27);
        editorSettingsHint_ = label(
            editorSettingsPanel_,
            "Grid color values are 0–1. Autosave 0 disables it; only open saved projects are autosaved.",
            12,
            292,
            680,
            46,
            MyGUI::Colour(.65f, .73f, .84f, 1));
        editorSettingsPanel_->setVisible(false);
        refreshEditorSettings();

        gameExportPanel_ =
            panel(editorScreen_, 0, 0, 760, 510, MyGUI::Colour(.035f, .047f, .071f, 1));
        gameExportTitle_ = label(
            gameExportPanel_, "EXPORT GAME", 12, 8, 600, 26, MyGUI::Colour(.58f, .76f, .98f, 1));
        exportCloseButton_ = button(gameExportPanel_, "Close", 0, 8, 64, 25);
        auto exportLabel = [&](const char* caption, int y) {
            label(gameExportPanel_, caption, 12, y, 130, 25, MyGUI::Colour(.75f, .82f, .91f, 1));
        };
        auto exportEdit = [&](int y, int maxLength) {
            auto* edit = widget<MyGUI::EditBox>(gameExportPanel_, "EditBox", 150, y, 460, 25);
            edit->setFontName(kFontName);
            edit->setEditStatic(false);
            edit->setMaxTextLength(maxLength);
            return edit;
        };
        exportLabel("Game name", 42);
        exportNameEdit_ = exportEdit(42, 64);
        exportLabel("Company", 78);
        exportCompanyEdit_ = exportEdit(78, 256);
        exportLabel("Version", 114);
        exportVersionEdit_ = exportEdit(114, 32);
        exportLabel("Description", 150);
        exportDescriptionEdit_ = exportEdit(150, 1024);
        exportLabel("Copyright", 186);
        exportCopyrightEdit_ = exportEdit(186, 1024);
        exportLabel("Start scene", 222);
        exportSceneCombo_ =
            widget<MyGUI::ComboBox>(gameExportPanel_, "ComboBox", 150, 222, 460, 25);
        exportSceneCombo_->setFontName(kFontName);
        exportSceneCombo_->setComboModeDrop(true);
        exportSceneCombo_->setMaxListLength(kComboPopupMaxHeight);
        exportLabel("Icon file", 258);
        exportIconEdit_ = exportEdit(258, 4096);
        exportIconBrowseButton_ = button(gameExportPanel_, "Browse...", 620, 258, 100, 25);
        exportLabel("New output folder", 294);
        exportOutputEdit_ = exportEdit(294, 4096);
        exportOutputBrowseButton_ = button(gameExportPanel_, "Browse...", 620, 294, 100, 25);
        exportLabel("Player template", 330);
        exportPlayerEdit_ = exportEdit(330, 4096);
        exportPlayerBrowseButton_ = button(gameExportPanel_, "Browse...", 620, 330, 100, 25);
        exportDebugButton_ = button(gameExportPanel_, "Debug Mode: Off", 150, 366, 140, 25);
        label(gameExportPanel_, "Chunk MiB", 320, 366, 100, 25, MyGUI::Colour(.75f, .82f, .91f, 1));
        exportChunkEdit_ = widget<MyGUI::EditBox>(gameExportPanel_, "EditBox", 420, 366, 90, 25);
        exportChunkEdit_->setFontName(kFontName);
        exportChunkEdit_->setEditStatic(false);
        exportChunkEdit_->setMaxTextLength(3);
        exportStartButton_ = button(gameExportPanel_, "Export Game", 150, 406, 120, 28);
        exportStatusLabel_ =
            label(gameExportPanel_,
                  "Choose an icon, output folder, and matching native player template.",
                  12,
                  450,
                  720,
                  48,
                  MyGUI::Colour(.65f, .73f, .84f, 1));
        gameExportPanel_->setVisible(false);

        buildMenus();
        hierarchyContextMenu_ = gui_.createWidget<MyGUI::PopupMenu>("PopupMenu",
                                                                    MyGUI::IntCoord(0, 0, 1, 1),
                                                                    MyGUI::Align::Default,
                                                                    "Popup",
                                                                    "HierarchyContextMenu");
        hierarchyContextMenu_->eventMenuCtrlAccept +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onMenuAccept);
        hierarchyContextMenu_->setVisible(false);
        centerTabs_->eventTabChangeSelect +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onCenterTabChanged);
        bottomTabs_->eventTabChangeSelect +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onBottomTabChanged);
        transformPivotCombo_->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onTransformPivotChange);
        transformToolCombo_->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onTransformToolChange);

        newProjectButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onNewProject);
        openProjectButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onOpenProject);
        openRecentButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onOpenRecent);
        levelDialogSubmitButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onLevelDialogSubmit);
        levelDialogCancelButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onLevelDialogCancel);
        recentList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRecentSelection);
        hierarchyList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onHierarchySelection);
        hierarchyList_->eventNotifyItem +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onHierarchyItemNotify);
        hierarchyList_->eventListSelectAccept +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onHierarchyItemActivate);
        assetList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAssetSelection);
        assetList_->eventListMouseItemActivate +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAssetActivate);
        assetRefreshButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRefreshAssets);
        assetFolderButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onNewAssetFolder);
        assetImportButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onImportAssets);
        scriptList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onScriptSelection);
        scriptList_->eventListMouseItemActivate +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onScriptActivate);
        scriptSource_->eventEditTextChange +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onScriptTextChange);
        scriptNewButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onNewScript);
        scriptSaveButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onSaveScript);
        scriptCheckButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onCheckScript);
        scriptAttachButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAttachScript);
        scriptFindButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onFindScriptText);
        consoleClearButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onClearConsole);
        tagsPageButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::showTagSettings);
        layersPageButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::showLayerSettings);
        projectSettingsCloseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::closeProjectSettings);
        tagSettingsList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onTagSettingsSelection);
        layerSettingsList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onLayerSettingsSelection);
        addTagButton_->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onAddTag);
        renameTagButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRenameTag);
        deleteTagButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onDeleteTag);
        addLayerButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAddLayer);
        deleteLayerButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onDeleteLayer);
        inputSettingsCloseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::closeInputSettings);
        inputBindingsList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onInputBindingSelection);
        inputBindingAddButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAddInputBinding);
        inputBindingRenameButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRenameInputBinding);
        inputBindingRemoveButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRemoveInputBinding);
        for (auto* bindingButton : inputBindingCaptureButtons_) {
            bindingButton->eventMouseButtonClick +=
                MyGUI::newDelegate(this, &MyGuiEditorApp::onCaptureInputBinding);
        }
        inputBindingClearButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onClearInputBinding);
        playButton_->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onPlay);
        pauseButton_->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onPause);
        stopButton_->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onStopPlay);
        editorSettingsCloseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::closeEditorSettings);
        gridVisibleButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onToggleEditorSetting);
        gameCollidersButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onToggleEditorSetting);
        instancingButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onToggleEditorSetting);
        applyEditorSettingsButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onApplyEditorSettings);
        exportCloseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::closeGameExport);
        exportIconBrowseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onBrowseGameExportPath);
        exportOutputBrowseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onBrowseGameExportPath);
        exportPlayerBrowseButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onBrowseGameExportPath);
        exportDebugButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onToggleGameExportDebug);
        exportStartButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onStartGameExport);
        const std::array<MyGUI::EditBox*, 9> exportEdits{exportNameEdit_,
                                                         exportCompanyEdit_,
                                                         exportVersionEdit_,
                                                         exportDescriptionEdit_,
                                                         exportCopyrightEdit_,
                                                         exportIconEdit_,
                                                         exportOutputEdit_,
                                                         exportPlayerEdit_,
                                                         exportChunkEdit_};
        for (auto* edit : exportEdits) {
            edit->eventEditTextChange +=
                MyGUI::newDelegate(this, &MyGuiEditorApp::onGameExportFormChange);
        }
        exportSceneCombo_->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onGameExportSceneChange);

        editorScreen_->setVisible(false);
        refreshRecentList();
        refreshRecentMenu();
        refreshAssetList();
        refreshScriptList();
        layout(1280, 720);
        refreshHierarchy();
        refreshInspector(true);
        updatePlaybackControls();
    }

    void layout(int width, int height) {
        width = std::max(width, 1);
        height = std::max(height, 1);
        launcherScreen_->setCoord(0, 0, width, height);
        launcherBackdrop_->setCoord(0, 0, width, height);
        launcherTitle_->setCoord(42, 38, std::max(300, width - 84), 56);
        launcherSubtitle_->setCoord(44, 94, std::max(300, width - 88), 34);
        newProjectButton_->setCoord(44, 158, 190, 48);
        openProjectButton_->setCoord(244, 158, 190, 48);
        recentList_->setCoord(
            44, 266, std::max(250, std::min(700, width - 88)), std::max(160, height - 380));
        openRecentButton_->setCoord(44, std::max(438, height - 104), 160, 40);
        launcherStatus_->setCoord(44, height - 54, std::max(300, width - 88), 34);

        editorScreen_->setCoord(0, 0, width, height);
        menuBar_->setCoord(0, 0, width, kMenuHeight);
        toolbar_->setCoord(0, kMenuHeight, width, kToolbarHeight);
        constexpr int playbackButtonWidth = 30;
        constexpr int playbackGap = 4;
        constexpr int playbackWidth = playbackButtonWidth * 3 + playbackGap * 2;
        const int playbackX = std::max(8, (width - playbackWidth) / 2);
        const int playbackY = kMenuHeight + (kToolbarHeight - 27) / 2;
        playButton_->setCoord(playbackX, playbackY, playbackButtonWidth, 27);
        pauseButton_->setCoord(
            playbackX + playbackButtonWidth + playbackGap, playbackY, playbackButtonWidth, 27);
        stopButton_->setCoord(playbackX + 2 * (playbackButtonWidth + playbackGap),
                              playbackY,
                              playbackButtonWidth,
                              27);
        transformPivotLabel_->setCoord(8, playbackY - kMenuHeight, 36, 27);
        transformPivotCombo_->setCoord(46, playbackY - kMenuHeight, 82, 27);
        transformToolCombo_->setCoord(132, playbackY - kMenuHeight, 82, 27);

        const int workspaceTop = kMenuHeight + kToolbarHeight;
        const int workspaceHeight = std::max(1, height - workspaceTop - kFooterHeight);
        const bool bottomVisible = panelVisible_[3] || panelVisible_[4] || panelVisible_[5];
        int leftWidth =
            panelVisible_[0] ? static_cast<int>(std::clamp(width * .19f, 150.0f, 275.0f)) : 0;
        int rightWidth =
            panelVisible_[1] ? static_cast<int>(std::clamp(width * .25f, 210.0f, 340.0f)) : 0;
        const int minCenter = std::min(220, width);
        if (leftWidth + rightWidth > width - minCenter) {
            const float room = static_cast<float>(std::max(0, width - minCenter));
            const float sides = static_cast<float>(leftWidth + rightWidth);
            leftWidth = static_cast<int>(leftWidth * room / sides);
            rightWidth = std::max(0, static_cast<int>(room) - leftWidth);
        }
        const int centerWidth = std::max(1, width - leftWidth - rightWidth);
        const int minUpperHeight = std::min(180, workspaceHeight / 2);
        const int maxBottomHeight = std::max(0, workspaceHeight - minUpperHeight);
        const int bottomHeight = bottomVisible ? std::clamp(workspaceHeight * 32 / 100,
                                                            std::min(135, maxBottomHeight),
                                                            std::min(300, maxBottomHeight))
                                               : 0;
        const int upperHeight = std::max(1, workspaceHeight - bottomHeight);
        const int bottomWidth = std::max(1, width - rightWidth);

        hierarchyPanel_->setVisible(panelVisible_[0]);
        inspectorPanel_->setVisible(panelVisible_[1]);
        centerTabs_->setVisible(panelVisible_[2] || panelVisible_[6]);
        scenePanel_->setVisible(panelVisible_[2]);
        bottomTabs_->setVisible(bottomVisible);
        hierarchyPanel_->setCoord(0, workspaceTop, leftWidth, upperHeight);
        inspectorPanel_->setCoord(width - rightWidth, workspaceTop, rightWidth, workspaceHeight);
        hierarchyTitle_->setCoord(8, 5, std::max(80, leftWidth - 16), 24);
        hierarchyList_->setCoord(6, 32, std::max(1, leftWidth - 12), std::max(1, upperHeight - 38));
        inspectorTitle_->setCoord(8, 5, std::max(80, rightWidth - 16), 24);
        inspectorScroll_->setCoord(
            5, 32, std::max(1, rightWidth - 10), std::max(1, workspaceHeight - 38));
        centerTabs_->setCoord(leftWidth, workspaceTop, centerWidth, upperHeight);
        const int scenePageWidth = std::max(1, sceneTab_->getWidth());
        const int scenePageHeight = std::max(1, sceneTab_->getHeight());
        scenePanel_->setCoord(0, 0, scenePageWidth, scenePageHeight);
        sceneHint_->setCoord(8, 4, std::max(1, scenePageWidth - 16), 23);
        sceneRect_ = panelVisible_[2] && centerTabs_->getIndexSelected() == 0
                         ? UiRect{static_cast<float>(scenePanel_->getAbsoluteLeft() + 4),
                                  static_cast<float>(scenePanel_->getAbsoluteTop() + 29),
                                  static_cast<float>(std::max(1, scenePageWidth - 8)),
                                  static_cast<float>(std::max(1, scenePageHeight - 33))}
                         : UiRect{};
        bottomTabs_->setCoord(
            0, workspaceTop + upperHeight, bottomWidth, std::max(1, bottomHeight));

        const int pageWidth = std::max(1, bottomWidth - 16);
        const int pageHeight = std::max(1, bottomHeight - 28);
        int scriptRight = std::max(8, pageWidth - 8);
        auto placeScriptControl = [&](MyGUI::Widget* control, int controlWidth) {
            scriptRight -= controlWidth;
            control->setCoord(scriptRight, 3, controlWidth, 23);
            scriptRight -= 4;
        };
        placeScriptControl(scriptFindButton_, 44);
        placeScriptControl(scriptFind_, 86);
        placeScriptControl(scriptAttachButton_, 56);
        placeScriptControl(scriptCheckButton_, 50);
        placeScriptControl(scriptSaveButton_, 48);
        placeScriptControl(scriptNewButton_, 48);
        scriptPathLabel_->setCoord(8, 3, std::max(60, scriptRight - 16), 23);
        scriptList_->setCoord(8, 31, 180, std::max(1, pageHeight - 62));
        scriptSource_->setCoord(
            196, 31, std::max(1, pageWidth - 204), std::max(1, pageHeight - 62));
        scriptDiagnostics_->setCoord(
            8, std::max(32, pageHeight - 27), std::max(1, pageWidth - 16), 22);
        assetPathLabel_->setCoord(8, 3, std::max(100, pageWidth - 275), 23);
        assetRefreshButton_->setCoord(std::max(8, pageWidth - 258), 3, 68, 23);
        assetFolderButton_->setCoord(std::max(80, pageWidth - 184), 3, 82, 23);
        assetImportButton_->setCoord(std::max(170, pageWidth - 94), 3, 78, 23);
        assetList_->setCoord(8, 31, std::max(1, pageWidth - 16), std::max(1, pageHeight - 62));
        assetDetailsLabel_->setCoord(
            8, std::max(32, pageHeight - 27), std::max(1, pageWidth - 16), 22);
        consoleClearButton_->setCoord(8, 4, 64, 23);
        consoleList_->setCoord(8, 32, std::max(1, pageWidth - 16), std::max(1, pageHeight - 38));
        gameHint_->setCoord(8, 4, std::max(1, gameTab_->getWidth() - 16), 23);
        gameRect_ = panelVisible_[6] && centerTabs_->getIndexSelected() == 1
                        ? UiRect{static_cast<float>(gameTab_->getAbsoluteLeft() + 4),
                                 static_cast<float>(gameTab_->getAbsoluteTop() + 29),
                                 static_cast<float>(std::max(1, gameTab_->getWidth() - 8)),
                                 static_cast<float>(std::max(1, gameTab_->getHeight() - 33))}
                        : UiRect{};

        footer_->setCoord(0, height - kFooterHeight, width, kFooterHeight);
        footerStatus_->setCoord(
            8, height - kFooterHeight + 1, std::max(1, width - 16), kFooterHeight - 2);
        levelDialogOverlay_->setCoord(0, 0, width, height);
        const int levelDialogWidth = std::max(320, std::min(380, width - 24));
        const int levelDialogHeight = std::min(170, std::max(132, height - 24));
        levelDialogPanel_->setCoord((width - levelDialogWidth) / 2,
                                    (height - levelDialogHeight) / 2,
                                    levelDialogWidth,
                                    levelDialogHeight);
        levelDialogTitle_->setCoord(12, 8, std::max(140, levelDialogWidth - 100), 26);
        const int levelDialogButtonY = std::max(86, levelDialogHeight - 36);
        levelDialogHint_->setCoord(
            12, 78, std::max(90, levelDialogWidth - 24), std::max(16, levelDialogButtonY - 84));
        levelNameEdit_->setCoord(112, 44, std::max(120, levelDialogWidth - 130), 25);
        levelDialogSubmitButton_->setCoord(levelDialogWidth - 184, levelDialogButtonY, 78, 27);
        levelDialogCancelButton_->setCoord(levelDialogWidth - 100, levelDialogButtonY, 78, 27);
        const int settingsWidth = std::max(1, std::min(660, width - 24));
        const int settingsHeight = std::max(1, std::min(500, height - 24));
        projectSettingsPanel_->setCoord((width - settingsWidth) / 2,
                                        (height - settingsHeight) / 2,
                                        settingsWidth,
                                        settingsHeight);
        projectSettingsTitle_->setCoord(12, 8, std::max(140, settingsWidth - 180), 26);
        tagsPageButton_->setCoord(12, 38, 70, 25);
        layersPageButton_->setCoord(88, 38, 78, 25);
        projectSettingsCloseButton_->setCoord(std::max(12, settingsWidth - 76), 8, 64, 25);
        const int settingsContentWidth = std::max(1, settingsWidth - 16);
        const int settingsContentHeight = std::max(1, settingsHeight - 80);
        const int settingsListWidth = std::min(240, std::max(120, settingsContentWidth * 36 / 100));
        tagSettingsPanel_->setCoord(8, 68, settingsContentWidth, settingsContentHeight);
        tagSettingsList_->setCoord(
            8, 8, settingsListWidth, std::max(1, settingsContentHeight - 16));
        tagNameEdit_->setCoord(settingsListWidth + 24,
                               8,
                               std::max(1, settingsContentWidth - settingsListWidth - 32),
                               25);
        addTagButton_->setCoord(settingsListWidth + 24, 42, 86, 25);
        renameTagButton_->setCoord(settingsListWidth + 116, 42, 82, 25);
        deleteTagButton_->setCoord(settingsListWidth + 204, 42, 82, 25);
        layerSettingsPanel_->setCoord(8, 68, settingsContentWidth, settingsContentHeight);
        layerSettingsList_->setCoord(
            8, 8, settingsListWidth, std::max(1, settingsContentHeight - 16));
        const int layerRight = settingsListWidth + 24;
        const int layerRightWidth = std::max(1, settingsContentWidth - settingsListWidth - 32);
        layerNameEdit_->setCoord(layerRight, 8, layerRightWidth, 25);
        addLayerButton_->setCoord(layerRight, 42, 68, 25);
        deleteLayerButton_->setCoord(layerRight + 76, 42, 82, 25);
        layerCollisionTitle_->setCoord(layerRight, 118, layerRightWidth, 24);
        layerCollisionHint_->setCoord(layerRight, 142, layerRightWidth, 38);
        layerCollisionMatrixScroll_->setCoord(
            layerRight, 182, layerRightWidth, std::max(1, settingsContentHeight - 190));

        const int inputWidth = std::max(1, std::min(720, width - 24));
        const int inputHeight = std::max(1, std::min(500, height - 24));
        inputSettingsPanel_->setCoord(
            (width - inputWidth) / 2, (height - inputHeight) / 2, inputWidth, inputHeight);
        inputSettingsTitle_->setCoord(12, 8, std::max(140, inputWidth - 100), 26);
        inputSettingsCloseButton_->setCoord(std::max(12, inputWidth - 76), 8, 64, 25);
        const int inputListWidth = std::min(250, std::max(140, (inputWidth - 32) * 34 / 100));
        const int inputRight = inputListWidth + 28;
        const int inputRightWidth = std::max(1, inputWidth - inputRight - 16);
        inputBindingsList_->setCoord(12, 42, inputListWidth, std::max(1, inputHeight - 56));
        inputBindingNameEdit_->setCoord(inputRight, 42, inputRightWidth, 25);
        inputBindingAddButton_->setCoord(inputRight, 76, 68, 25);
        inputBindingRenameButton_->setCoord(inputRight + 72, 76, 82, 25);
        inputBindingRemoveButton_->setCoord(inputRight + 158, 76, 82, 25);
        for (int slot = 0; slot < 3; ++slot) {
            inputBindingCaptureButtons_[std::size_t(slot)]->setCoord(
                inputRight, 126 + slot * 38, inputRightWidth, 28);
        }
        inputBindingClearButton_->setCoord(inputRight, 250, 154, 25);
        inputSettingsHint_->setCoord(
            inputRight, 294, inputRightWidth, std::max(32, inputHeight - 310));

        const int editorWidth = std::max(1, std::min(720, width - 24));
        const int editorHeight = std::max(1, std::min(420, height - 24));
        editorSettingsPanel_->setCoord(
            (width - editorWidth) / 2, (height - editorHeight) / 2, editorWidth, editorHeight);
        editorSettingsTitle_->setCoord(12, 8, std::max(140, editorWidth - 100), 26);
        editorSettingsCloseButton_->setCoord(std::max(12, editorWidth - 76), 8, 64, 25);
        gridVisibleButton_->setCoord(12, 42, 145, 26);
        gameCollidersButton_->setCoord(165, 42, 205, 26);
        instancingButton_->setCoord(378, 42, 160, 26);
        gridPlaneCombo_->setCoord(120, 82, 150, 25);
        gridCellsEdit_->setCoord(366, 82, 92, 25);
        gridSpacingEdit_->setCoord(560, 82, 120, 25);
        for (std::size_t axis = 0; axis < 3; ++axis) {
            gridPositionEdits_[axis]->setCoord(108 + int(axis) * 220, 124, 110, 25);
            gridColorEdits_[axis]->setCoord(108 + int(axis) * 220, 164, 110, 25);
        }
        scrollZoomSpeedEdit_->setCoord(154, 204, 110, 25);
        autosaveSecondsEdit_->setCoord(436, 204, 110, 25);
        applyEditorSettingsButton_->setCoord(12, 250, 80, 27);
        editorSettingsHint_->setCoord(12, 292, std::max(1, editorWidth - 24), 46);

        const int exportWidth = std::max(1, std::min(760, width - 24));
        const int exportHeight = std::max(1, std::min(510, height - 24));
        gameExportPanel_->setCoord(
            (width - exportWidth) / 2, (height - exportHeight) / 2, exportWidth, exportHeight);
        gameExportTitle_->setCoord(12, 8, std::max(140, exportWidth - 100), 26);
        exportCloseButton_->setCoord(std::max(12, exportWidth - 76), 8, 64, 25);
        const int exportBrowseX = std::max(150, exportWidth - 140);
        const int exportEditWidth = std::max(1, exportBrowseX - 160);
        exportNameEdit_->setCoord(150, 42, exportEditWidth, 25);
        exportCompanyEdit_->setCoord(150, 78, exportEditWidth, 25);
        exportVersionEdit_->setCoord(150, 114, exportEditWidth, 25);
        exportDescriptionEdit_->setCoord(150, 150, exportEditWidth, 25);
        exportCopyrightEdit_->setCoord(150, 186, exportEditWidth, 25);
        exportSceneCombo_->setCoord(150, 222, exportEditWidth, 25);
        exportIconEdit_->setCoord(150, 258, exportEditWidth, 25);
        exportOutputEdit_->setCoord(150, 294, exportEditWidth, 25);
        exportPlayerEdit_->setCoord(150, 330, exportEditWidth, 25);
        exportIconBrowseButton_->setCoord(exportBrowseX, 258, 100, 25);
        exportOutputBrowseButton_->setCoord(exportBrowseX, 294, 100, 25);
        exportPlayerBrowseButton_->setCoord(exportBrowseX, 330, 100, 25);
        exportDebugButton_->setCoord(150, 366, 140, 25);
        exportChunkEdit_->setCoord(420, 366, 90, 25);
        exportStartButton_->setCoord(150, 406, 120, 28);
        exportStatusLabel_->setCoord(12, 450, std::max(1, exportWidth - 24), 48);
        inspectorNeedsRefresh_ = true;
    }

    void refreshRecentList() {
        ignoreRecentChange_ = true;
        recentList_->removeAllItems();
        for (const auto& path : recent_.paths()) {
            std::string item = std::filesystem::path(path).stem().string();
            item += "   —   ";
            item += path;
            recentList_->addItem(MyGUI::UString(item));
        }
        recentSelection_ = 0;
        if (recentList_->getItemCount() > 0) {
            recentList_->setIndexSelected(0);
        }
        ignoreRecentChange_ = false;
        refreshRecentMenu();
    }

    void refreshHierarchy() {
        if (!hierarchyList_) {
            return;
        }
        ignoreHierarchyChange_ = true;
        hierarchyList_->removeAllItems();
        hierarchyRows_.clear();
        hierarchyDepths_.clear();
        hierarchyHasChildren_.clear();

        auto entities = world_.entities();
        std::sort(
            entities.begin(), entities.end(), [](Entity a, Entity b) { return a.index < b.index; });
        entities.erase(std::remove_if(entities.begin(),
                                      entities.end(),
                                      [this](Entity entity) {
                                          return !world_.has<Transform>(entity) ||
                                                 world_.has<TerrainTreeMember>(entity);
                                      }),
                       entities.end());
        hierarchyCollapsedNodes_.erase(std::remove_if(hierarchyCollapsedNodes_.begin(),
                                                      hierarchyCollapsedNodes_.end(),
                                                      [this](Entity entity) {
                                                          return !world_.alive(entity) ||
                                                                 !world_.has<Transform>(entity);
                                                      }),
                                       hierarchyCollapsedNodes_.end());
        if (world_.alive(selected_) && world_.has<Transform>(selected_)) {
            unsigned depth = 0;
            for (Entity parent = getParent(world_, selected_); parent != Entity{} && depth < 128;
                 parent = getParent(world_, parent), ++depth) {
                hierarchyCollapsedNodes_.erase(std::remove(hierarchyCollapsedNodes_.begin(),
                                                           hierarchyCollapsedNodes_.end(),
                                                           parent),
                                               hierarchyCollapsedNodes_.end());
            }
        }

        const std::size_t noEntity = std::numeric_limits<std::size_t>::max();
        std::vector<std::size_t> entityPositions(world_.entitySlotCount(), noEntity);
        for (std::size_t i = 0; i < entities.size(); ++i) {
            if (entities[i].index < entityPositions.size()) {
                entityPositions[entities[i].index] = i;
            }
        }
        std::vector<std::vector<std::size_t>> children(entities.size());
        std::vector<std::size_t> roots;
        roots.reserve(entities.size());
        for (std::size_t i = 0; i < entities.size(); ++i) {
            const Entity parent = getParent(world_, entities[i]);
            const std::size_t parentIndex =
                parent.index < entityPositions.size() ? entityPositions[parent.index] : noEntity;
            if (parent != Entity{} && parentIndex != noEntity && entities[parentIndex] == parent) {
                children[parentIndex].push_back(i);
            } else {
                roots.push_back(i);
            }
        }

        const std::string levelName = levels_ && !levels_->current().empty() ? levels_->current()
                                      : currentProject_.empty()
                                          ? std::string("Untitled")
                                          : std::filesystem::path(currentProject_).stem().string();
        const bool levelHasObjects = !entities.empty();
        std::string levelRow;
        if (levelHasObjects) {
            levelRow = hierarchyRootCollapsed_ ? "[+] " : "[-] ";
        } else {
            levelRow = "    ";
        }
        hierarchyList_->addItem(MyGUI::UString(levelRow + levelName));
        hierarchyRows_.push_back({});
        hierarchyDepths_.push_back(0);
        hierarchyHasChildren_.push_back(levelHasObjects);

        std::vector<bool> visited(entities.size(), false);
        auto skipNode = [&](auto&& self, std::size_t nodeIndex) -> void {
            if (visited[nodeIndex]) {
                return;
            }
            visited[nodeIndex] = true;
            for (const std::size_t child : children[nodeIndex]) {
                self(self, child);
            }
        };
        auto appendNode = [&](auto&& self, std::size_t nodeIndex, unsigned depth) -> void {
            if (visited[nodeIndex]) {
                return;
            }
            visited[nodeIndex] = true;
            const Entity entity = entities[nodeIndex];
            const bool hasChildren = !children[nodeIndex].empty();
            const bool collapsed =
                hasChildren && std::find(hierarchyCollapsedNodes_.begin(),
                                         hierarchyCollapsedNodes_.end(),
                                         entity) != hierarchyCollapsedNodes_.end();
            const auto* name = world_.tryGet<ObjectName>(entity);
            std::string row;
            row.assign(std::min(depth, 12u) * 2, ' ');
            if (hasChildren) {
                // The disclosure prefix is the click target in onHierarchyItemNotify.
                row += collapsed ? "[+] " : "[-] ";
            } else {
                row += "    ";
            }
            row += name && !name->value.empty() ? name->value
                                                : "Object " + std::to_string(entity.index);
            hierarchyList_->addItem(MyGUI::UString(row));
            hierarchyRows_.push_back(entity);
            hierarchyDepths_.push_back(std::min(depth, 12u));
            hierarchyHasChildren_.push_back(hasChildren);
            if (entity == selected_) {
                hierarchyList_->setIndexSelected(hierarchyRows_.size() - 1);
            }
            for (const std::size_t child : children[nodeIndex]) {
                if (collapsed) {
                    skipNode(skipNode, child);
                } else {
                    self(self, child, depth + 1);
                }
            }
        };
        if (!hierarchyRootCollapsed_) {
            for (const std::size_t root : roots) {
                appendNode(appendNode, root, 1);
            }
            for (std::size_t i = 0; i < entities.size(); ++i) {
                if (!visited[i]) {
                    appendNode(appendNode, i, 1);
                }
            }
        }

        ignoreHierarchyChange_ = false;
        hierarchyDirty_ = false;
        hierarchyRefreshPending_ = false;
    }

    void rebuildHierarchy() {
        refreshHierarchy();
    }

    static const std::array<const char*, 34>& componentChoiceNames() {
        static const std::array<const char*, 34> names{"Mesh Renderer",
                                                       "Collider",
                                                       "Rigid Body",
                                                       "Camera",
                                                       "Directional Light",
                                                       "Point Light",
                                                       "Spot Light",
                                                       "Audio Source",
                                                       "Audio Listener",
                                                       "Particle System",
                                                       "Luau Script",
                                                       "Terrain",
                                                       "Skybox",
                                                       "Fog",
                                                       "River",
                                                       "Water",
                                                       "Cloud System",
                                                       "Light Shafts",
                                                       "Laser",
                                                       "Raycast",
                                                       "Character Controller",
                                                       "FPS Camera",
                                                       "TPS Camera",
                                                       "Timer",
                                                       "Wind",
                                                       "Vehicle",
                                                       "Decal",
                                                       "Camera Effects",
                                                       "Animator",
                                                       "Animation",
                                                       "Navigation Agent",
                                                       "Navigation Obstacle",
                                                       "Bone Attachment",
                                                       "Recoil"};
        return names;
    }

    void ownInspectorWidget(MyGUI::Widget* widget) {
        inspectorWidgets_.push_back(widget);
    }

    bool addInspectorSection(InspectorSection section, const char* title, int& y) {
        const auto index = static_cast<std::size_t>(section);
        const bool expanded = inspectorSectionExpanded_[index];
        const std::string caption = std::string(expanded ? "[-] " : "[+] ") + title;
        auto* header = button(inspectorScroll_,
                              caption.c_str(),
                              8,
                              y,
                              std::max(1, inspectorScroll_->getWidth() - 24),
                              23);
        header->setTextAlign(MyGUI::Align::Left | MyGUI::Align::VCenter);
        header->setUserData(static_cast<int>(index));
        header->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onInspectorSectionToggle);
        ownInspectorWidget(header);
        y += 26;
        return expanded;
    }

    MyGUI::TextBox* addInspectorLabel(const std::string& text, int& y, int height = 22) {
        auto* result = label(inspectorScroll_,
                             text.c_str(),
                             8,
                             y,
                             std::max(1, inspectorScroll_->getWidth() - 24),
                             height,
                             MyGUI::Colour(.64f, .74f, .88f, 1));
        ownInspectorWidget(result);
        y += height + 2;
        return result;
    }

    MyGUI::Button*
    addInspectorToggle(const char* caption, bool enabled, InspectorField field, int& y) {
        auto* result = button(inspectorScroll_,
                              (std::string(caption) + (enabled ? ": On" : ": Off")).c_str(),
                              8,
                              y,
                              std::max(1, inspectorScroll_->getWidth() - 24),
                              23);
        result->setUserData(InspectorBinding{selected_, field, 0});
        result->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onInspectorToggle);
        ownInspectorWidget(result);
        y += 26;
        return result;
    }

    MyGUI::EditBox* addInspectorEdit(
        const char* caption, const std::string& value, InspectorField field, int axis, int& y) {
        const int contentWidth = std::max(1, inspectorScroll_->getWidth() - 24);
        const int labelWidth = std::min(92, std::max(58, contentWidth / 3));
        auto* name = label(
            inspectorScroll_, caption, 8, y, labelWidth, 23, MyGUI::Colour(.72f, .77f, .85f, 1));
        ownInspectorWidget(name);
        auto* result = widget<MyGUI::EditBox>(inspectorScroll_,
                                              "EditBox",
                                              8 + labelWidth,
                                              y,
                                              std::max(1, contentWidth - labelWidth),
                                              23);
        result->setFontName(kFontName);
        result->setEditStatic(false);
        result->setMaxTextLength(256);
        result->setCaption(value);
        result->setUserData(InspectorBinding{selected_, field, axis});
        result->eventEditSelectAccept +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onInspectorEditAccept);
        ownInspectorWidget(result);
        if (field == InspectorField::Name && axis == 0) {
            inspectorNameEdit_ = result;
        }
        y += 26;
        return result;
    }

    MyGUI::ComboBox* addInspectorCombo(const char* caption,
                                       const std::vector<std::pair<std::string, MyGUI::Any>>& items,
                                       std::size_t selected,
                                       InspectorField field,
                                       int& y) {
        const int contentWidth = std::max(1, inspectorScroll_->getWidth() - 24);
        const int labelWidth = std::min(92, std::max(58, contentWidth / 3));
        auto* name = label(
            inspectorScroll_, caption, 8, y, labelWidth, 23, MyGUI::Colour(.72f, .77f, .85f, 1));
        ownInspectorWidget(name);
        auto* result = widget<MyGUI::ComboBox>(inspectorScroll_,
                                               "ComboBox",
                                               8 + labelWidth,
                                               y,
                                               std::max(1, contentWidth - labelWidth),
                                               23);
        result->setFontName(kFontName);
        result->setComboModeDrop(true);
        result->setMaxListLength(kComboPopupMaxHeight);
        for (const auto& [itemName, data] : items) {
            result->addItem(MyGUI::UString(itemName), data);
        }
        if (!items.empty()) {
            result->setIndexSelected(std::min(selected, items.size() - 1));
        }
        result->setUserData(InspectorBinding{selected_, field, 0});
        result->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onInspectorComboChange);
        ownInspectorWidget(result);
        y += 26;
        return result;
    }

    void addInspectorFloat(const char* caption, float value, InspectorField field, int& y) {
        addInspectorEdit(caption, numberText(value), field, 0, y);
    }

    void addInspectorVector(const char* caption, Vec3 value, InspectorField field, int& y) {
        const int contentWidth = std::max(1, inspectorScroll_->getWidth() - 24);
        const int labelWidth = std::min(92, std::max(58, contentWidth / 3));
        auto* name = label(
            inspectorScroll_, caption, 8, y, labelWidth, 23, MyGUI::Colour(.72f, .77f, .85f, 1));
        ownInspectorWidget(name);
        const int gap = 3;
        const int valueWidth = std::max(1, (contentWidth - labelWidth - gap * 2) / 3);
        const float values[]{value.x, value.y, value.z};
        for (int axis = 0; axis < 3; ++axis) {
            auto* edit = widget<MyGUI::EditBox>(inspectorScroll_,
                                                "EditBox",
                                                8 + labelWidth + axis * (valueWidth + gap),
                                                y,
                                                valueWidth,
                                                23);
            edit->setFontName(kFontName);
            edit->setEditStatic(false);
            edit->setMaxTextLength(32);
            edit->setCaption(numberText(values[axis]));
            edit->setUserData(InspectorBinding{selected_, field, axis});
            edit->eventEditSelectAccept +=
                MyGUI::newDelegate(this, &MyGuiEditorApp::onInspectorEditAccept);
            ownInspectorWidget(edit);
        }
        y += 26;
    }

    void addComponentChoiceCombo(int& y) {
        const int contentWidth = std::max(1, inspectorScroll_->getWidth() - 24);
        const int labelWidth = std::min(92, std::max(58, contentWidth / 3));
        auto* name = label(inspectorScroll_,
                           "Component",
                           8,
                           y,
                           labelWidth,
                           23,
                           MyGUI::Colour(.72f, .77f, .85f, 1));
        ownInspectorWidget(name);
        componentCombo_ = widget<MyGUI::ComboBox>(inspectorScroll_,
                                                  "ComboBox",
                                                  8 + labelWidth,
                                                  y,
                                                  std::max(1, contentWidth - labelWidth),
                                                  23);
        componentCombo_->setFontName(kFontName);
        componentCombo_->setComboModeDrop(true);
        componentCombo_->setMaxListLength(kComboPopupMaxHeight);
        const auto& names = componentChoiceNames();
        for (std::size_t i = 0; i < names.size(); ++i) {
            componentCombo_->addItem(names[i], MyGUI::Any(static_cast<int>(i)));
        }
        addComponentSelection_ = std::clamp(addComponentSelection_, 0, int(names.size()) - 1);
        componentCombo_->setIndexSelected(static_cast<std::size_t>(addComponentSelection_));
        componentCombo_->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onComponentChoice);
        ownInspectorWidget(componentCombo_);
        y += 26;
        const int buttonWidth = (contentWidth - 4) / 2;
        auto* add = button(inspectorScroll_, "Add Component", 8, y, buttonWidth, 23);
        auto* remove =
            button(inspectorScroll_, "Remove Component", 8 + buttonWidth + 4, y, buttonWidth, 23);
        add->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onAddComponent);
        remove->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRemoveComponent);
        ownInspectorWidget(add);
        ownInspectorWidget(remove);
        y += 28;
    }

    void refreshInspector(bool force) {
        if (!inspectorScroll_ || (!force && !inspectorNeedsRefresh_)) {
            return;
        }
        if (!force) {
            if (auto* focus = MyGUI::InputManager::getInstance().getKeyFocusWidget()) {
                for (const auto* widget : inspectorWidgets_) {
                    if (widget == focus) {
                        return;
                    }
                }
            }
        }
        inspectorNeedsRefresh_ = false;
        ignoreInspectorChange_ = true;
        for (auto* widget : inspectorWidgets_) {
            gui_.destroyWidget(widget);
        }
        inspectorWidgets_.clear();
        componentCombo_ = nullptr;
        inspectorNameEdit_ = nullptr;
        int y = 5;
        if (!world_.alive(selected_) || !world_.has<Transform>(selected_)) {
            addInspectorLabel("Select a GameObject in Hierarchy or Scene.", y, 38);
            inspectorScroll_->setCanvasSize(std::max(1, inspectorScroll_->getWidth() - 4), y + 6);
            ignoreInspectorChange_ = false;
            return;
        }

        const auto* objectName = world_.tryGet<ObjectName>(selected_);
        const std::string name = objectName ? objectName->value : "";
        addInspectorEdit("Name", name, InspectorField::Name, 0, y);
        const bool active =
            !world_.has<ObjectActivity>(selected_) || world_.get<ObjectActivity>(selected_).enabled;
        addInspectorToggle("Enabled", active, InspectorField::ObjectEnabled, y);
        addInspectorToggle(
            "Static", world_.get<Transform>(selected_).isStatic, InspectorField::StaticToggle, y);

        std::vector<std::pair<std::string, MyGUI::Any>> tags;
        std::size_t tagSelected = 0;
        const auto tag = TagSettings::get(world_, selected_);
        for (std::size_t i = 0; i < TagSettings::names.size(); ++i) {
            tags.emplace_back(TagSettings::names[i], MyGUI::Any(TagSettings::names[i]));
            if (TagSettings::names[i] == tag) {
                tagSelected = i;
            }
        }
        addInspectorCombo("Tag", tags, tagSelected, InspectorField::Tag, y);

        const int layer = LayerSettings::effective(world_, selected_);
        std::vector<std::pair<std::string, MyGUI::Any>> layers;
        std::size_t layerSelected = 0;
        for (int i = 0; i < 32; ++i) {
            if (LayerSettings::names[i].empty()) {
                continue;
            }
            layers.emplace_back(LayerSettings::names[i], MyGUI::Any(i));
            if (i == layer) {
                layerSelected = layers.size() - 1;
            }
        }
        addInspectorCombo("Layer", layers, layerSelected, InspectorField::Layer, y);

        if (addInspectorSection(InspectorSection::Transform, "TRANSFORM", y)) {
            const Transform local = localTransform(world_, selected_);
            addInspectorVector("Position", local.position, InspectorField::Position, y);
            addInspectorVector(
                "Rotation", rotationToEuler(local.rotation), InspectorField::Rotation, y);
            addInspectorVector("Scale", local.scale, InspectorField::Scale, y);
        }

        addInspectorLabel("ADD COMPONENT", y);
        addComponentChoiceCombo(y);

        if (const auto* mesh = world_.tryGet<MeshRenderer>(selected_)) {
            if (addInspectorSection(InspectorSection::MeshRenderer, "MESH RENDERER", y)) {
                addInspectorVector("Color", mesh->color, InspectorField::MeshColor, y);
                addInspectorFloat("Specular", mesh->specular, InspectorField::MeshSpecular, y);
                addInspectorToggle(
                    "Cast shadows", mesh->castShadow, InspectorField::MeshCastShadow, y);
                addInspectorToggle(
                    "Checkerboard", mesh->checkerboard, InspectorField::MeshCheckerboard, y);
                if (!mesh->model.empty()) {
                    addInspectorLabel("Model: " + mesh->model, y, 32);
                }
                if (!mesh->material.empty()) {
                    addInspectorLabel("Material: " + mesh->material, y, 32);
                }
            }
        }
        if (const auto* collider = world_.tryGet<Collider>(selected_)) {
            if (addInspectorSection(InspectorSection::Collider, "COLLIDER", y)) {
                const std::array<std::string, 5> shapes{"Box", "Sphere", "Capsule", "Cone", "Mesh"};
                std::vector<std::pair<std::string, MyGUI::Any>> items;
                for (int i = 0; i < int(shapes.size()); ++i) {
                    items.emplace_back(shapes[i], MyGUI::Any(i));
                }
                addInspectorCombo("Shape",
                                  items,
                                  static_cast<std::size_t>(collider->shape),
                                  InspectorField::ColliderShape,
                                  y);
                addInspectorVector("Size", collider->size, InspectorField::ColliderSize, y);
                addInspectorVector("Center", collider->center, InspectorField::ColliderCenter, y);
                addInspectorFloat(
                    "Friction", collider->friction, InspectorField::ColliderFriction, y);
                addInspectorFloat(
                    "Bounce", collider->bounciness, InspectorField::ColliderBounce, y);
                addInspectorFloat("Radius", collider->radius, InspectorField::ColliderRadius, y);
                addInspectorFloat("Height", collider->height, InspectorField::ColliderHeight, y);
                addInspectorToggle(
                    "Trigger", collider->isTrigger, InspectorField::ColliderTrigger, y);
            }
        }
        if (const auto* body = world_.tryGet<RigidBody>(selected_)) {
            if (addInspectorSection(InspectorSection::RigidBody, "RIGID BODY", y)) {
                addInspectorFloat("Mass", body->mass, InspectorField::RigidbodyMass, y);
                addInspectorFloat("Drag", body->drag, InspectorField::RigidbodyDrag, y);
                addInspectorToggle(
                    "Use gravity", body->useGravity, InspectorField::RigidbodyGravity, y);
                addInspectorToggle(
                    "Kinematic", body->isKinematic, InspectorField::RigidbodyKinematic, y);
            }
        }
        if (const auto* camera = world_.tryGet<Camera>(selected_)) {
            if (addInspectorSection(InspectorSection::Camera, "CAMERA", y)) {
                addInspectorToggle(
                    "Active camera", camera->active, InspectorField::CameraActive, y);
                addInspectorToggle(
                    "Orthographic", camera->orthographic, InspectorField::CameraOrthographic, y);
                addInspectorFloat(
                    "Field of view", camera->fieldOfView, InspectorField::CameraFov, y);
                addInspectorFloat("Near clip", camera->nearClip, InspectorField::CameraNear, y);
                addInspectorFloat("Far clip", camera->farClip, InspectorField::CameraFar, y);
            }
        }
        const LightSettings* light = world_.tryGet<DirectionalLight>(selected_);
        if (!light) {
            light = world_.tryGet<PointLight>(selected_);
        }
        if (!light) {
            light = world_.tryGet<SpotLight>(selected_);
        }
        if (light) {
            if (addInspectorSection(InspectorSection::Light, "LIGHT", y)) {
                addInspectorToggle("Enabled", light->enabled, InspectorField::LightEnabled, y);
                addInspectorToggle("Shadows", light->shadows, InspectorField::LightShadows, y);
                addInspectorVector("Color", light->color, InspectorField::LightColor, y);
                addInspectorFloat("Intensity", light->intensity, InspectorField::LightIntensity, y);
                addInspectorFloat("Range", light->range, InspectorField::LightRange, y);
                if (world_.has<SpotLight>(selected_)) {
                    addInspectorFloat(
                        "Inner angle", light->innerAngle, InspectorField::LightInnerAngle, y);
                    addInspectorFloat(
                        "Outer angle", light->outerAngle, InspectorField::LightOuterAngle, y);
                }
            }
        }
        if (const auto* source = world_.tryGet<AudioSource>(selected_)) {
            if (addInspectorSection(InspectorSection::AudioSource, "AUDIO SOURCE", y)) {
                addInspectorEdit("Clip", source->clip, InspectorField::Name, 1, y);
                addInspectorFloat("Volume", source->volume, InspectorField::AudioVolume, y);
                addInspectorFloat("Pitch", source->pitch, InspectorField::AudioPitch, y);
                addInspectorFloat("Distance", source->distance, InspectorField::AudioDistance, y);
                addInspectorFloat("Spatial blend", source->blend, InspectorField::AudioBlend, y);
                addInspectorToggle("Looping", source->looping, InspectorField::AudioLooping, y);
                addInspectorToggle("Muted", source->muted, InspectorField::AudioMuted, y);
            }
        }
        if (world_.has<LuauScript>(selected_)) {
            if (addInspectorSection(InspectorSection::LuauScript, "LUAU SCRIPT", y)) {
                const auto& script = world_.get<LuauScript>(selected_);
                addInspectorLabel(script.path.empty() ? "No script attached" : script.path, y, 30);
                if (!script.additional.empty()) {
                    addInspectorLabel(
                        "Additional scripts: " + std::to_string(script.additional.size()), y);
                }
            }
        }
        if (world_.has<Terrain>(selected_)) {
            if (addInspectorSection(InspectorSection::Terrain, "TERRAIN", y)) {
                addInspectorLabel("Use the terrain editor for sculpting and painting.", y, 30);
            }
        }
        inspectorScroll_->setCanvasSize(std::max(1, inspectorScroll_->getWidth() - 4), y + 8);
        ignoreInspectorChange_ = false;
    }

    static std::string numberText(float value) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(3) << value;
        return text.str();
    }

    void relayout() {
        int width = 1, height = 1;
        SDL_GetWindowSize(window_, &width, &height);
        layout(width, height);
    }

    void onCenterTabChanged(MyGUI::TabControl*, std::size_t index) {
        if (index >= 2) {
            return;
        }
        const std::size_t panelIndex = index == 0 ? 2 : 6;
        panelVisible_[panelIndex] = true;
        if (windowsMenuItems_[panelIndex]) {
            windowsMenuItems_[panelIndex]->setItemChecked(true);
        }
        relayout();
    }

    void onTransformPivotChange(MyGUI::ComboBox*, std::size_t index) {
        if (transformDragging_) {
            finishTransformDrag();
        }
        centerPivot_ = index == 1;
        setStatus(centerPivot_ ? "Transform pivot set to Center."
                               : "Transform pivot set to Origin.");
    }

    void onTransformToolChange(MyGUI::ComboBox*, std::size_t index) {
        if (transformDragging_) {
            finishTransformDrag();
        }
        transformTool_ = index == 1   ? SceneTransformTool::Rotate
                         : index == 2 ? SceneTransformTool::Scale
                                      : SceneTransformTool::Move;
        setStatus(transformTool_ == SceneTransformTool::Move
                      ? "Move tool selected. Drag a colored axis to translate the object."
                  : transformTool_ == SceneTransformTool::Rotate
                      ? "Rotate tool selected. Drag a colored ring to rotate the object."
                      : "Scale tool selected. Drag a colored axis to resize the object.");
    }

    void onBottomTabChanged(MyGUI::TabControl*, std::size_t index) {
        static constexpr std::array<std::size_t, 3> panelIndices{5, 4, 3};
        if (index >= panelIndices.size()) {
            return;
        }
        const std::size_t panelIndex = panelIndices[index];
        panelVisible_[panelIndex] = true;
        if (windowsMenuItems_[panelIndex]) {
            windowsMenuItems_[panelIndex]->setItemChecked(true);
        }
        relayout();
    }

    void togglePanel(int index) {
        if (index < 0 || index >= int(panelVisible_.size())) {
            return;
        }
        if (index < 3) {
            panelVisible_[std::size_t(index)] = !panelVisible_[std::size_t(index)];
            if (index == 2 && centerTabs_) {
                if (panelVisible_[2]) {
                    centerTabs_->setIndexSelected(0);
                } else if (centerTabs_->getIndexSelected() == 0 && panelVisible_[6]) {
                    centerTabs_->setIndexSelected(1);
                }
            }
        } else if (index == 6) {
            panelVisible_[6] = true;
            if (centerTabs_) {
                centerTabs_->setIndexSelected(1);
            }
        } else {
            panelVisible_[std::size_t(index)] = true;
            if (bottomTabs_) {
                const std::size_t tabIndex = index == 3 ? 2 : (index == 4 ? 1 : 0);
                bottomTabs_->setIndexSelected(tabIndex);
            }
        }
        if (windowsMenuItems_[std::size_t(index)]) {
            windowsMenuItems_[std::size_t(index)]->setItemChecked(
                panelVisible_[std::size_t(index)]);
        }
        relayout();
    }

    void onMenuAccept(MyGUI::MenuControl*, MyGUI::MenuItem* item) {
        if (!item) {
            return;
        }
        const std::string id = item->getItemId();
        const auto* data = item->getItemData<std::string>(false);
        if (id == "project.new") {
            onNewProject(nullptr);
        } else if (id == "project.open") {
            onOpenProject(nullptr);
        } else if (id == "project.openRecent" && data) {
            openRecentProject(*data);
        } else if (id == "project.openLevel" && data) {
            openLevel(*data);
        } else if (id == "project.save") {
            saveProject();
        } else if (id == "project.saveAs") {
            onSaveAs();
        } else if (id == "project.saveLevel") {
            onSaveLevel(nullptr);
        } else if (id == "project.newLevel") {
            onCreateLevel(nullptr);
        } else if (id == "hierarchy.level.rename") {
            openLevelDialog(true);
        } else if (id == "hierarchy.rename") {
            selectHierarchyContextEntity();
            beginRenameSelected();
        } else if (id == "hierarchy.duplicate") {
            selectHierarchyContextEntity();
            duplicateSelected();
        } else if (id == "hierarchy.unparent") {
            unparentHierarchyContextEntity();
        } else if (id == "hierarchy.delete") {
            selectHierarchyContextEntity();
            deleteSelected();
        } else if (id == "hierarchy.wheels") {
            selectHierarchyContextEntity();
            if (world_.alive(selected_) && world_.has<Vehicle>(selected_)) {
                history_->commit(world_, selected_);
                Vehicles::createWheelMeshes(world_, selected_, meshes_[3]);
                updateHierarchy(world_);
                history_->commit(world_, selected_);
                hierarchyDirty_ = true;
                refreshHierarchy();
                inspectorNeedsRefresh_ = true;
                setStatus("Created missing vehicle wheel meshes.");
            }
        } else if (id == "hierarchy.create.object" && data) {
            try {
                const int type = std::stoi(*data);
                const Entity parent = hierarchyContextIsRoot_ || hierarchyContextIsEmpty_
                                          ? Entity{}
                                          : hierarchyContextEntity_;
                createObject(type, parent);
            } catch (const std::exception&) {
                setStatus("Invalid hierarchy Create menu selection.");
            }
        } else if (id == "project.exportGame") {
            openGameExport();
        } else if (id == "project.backup") {
            onBackupProject();
        } else if (id == "project.tags") {
            openProjectSettings(false);
        } else if (id == "project.layers") {
            openProjectSettings(true);
        } else if (id == "project.inputSettings") {
            openInputSettings();
        } else if (id == "app.quit") {
            onExit(nullptr);
        } else if (id == "edit.undo") {
            onUndo(nullptr);
        } else if (id == "edit.redo") {
            onRedo(nullptr);
        } else if (id == "edit.duplicate") {
            onDuplicate(nullptr);
        } else if (id == "edit.copy") {
            copySelected();
        } else if (id == "edit.paste") {
            pasteSelected();
        } else if (id == "edit.delete") {
            deleteSelected();
        } else if (id == "create.object" && data) {
            try {
                createObject(std::stoi(*data));
            } catch (const std::exception&) {
                setStatus("Invalid Create menu selection.");
            }
        } else if (id == "view.frameAll") {
            onFrameAll(nullptr);
        } else if (id.rfind("window.", 0) == 0) {
            if (id == "window.reset") {
                panelVisible_.fill(true);
                if (bottomTabs_) {
                    bottomTabs_->setIndexSelected(0);
                }
                if (centerTabs_) {
                    centerTabs_->setIndexSelected(0);
                }
                for (std::size_t i = 0; i < windowsMenuItems_.size(); ++i) {
                    if (windowsMenuItems_[i]) {
                        windowsMenuItems_[i]->setItemChecked(true);
                    }
                }
                relayout();
            } else {
                try {
                    togglePanel(std::stoi(id.substr(7)));
                } catch (const std::exception&) {
                }
            }
        } else if (id == "debug.gameColliders") {
            showGameColliders_ = !showGameColliders_;
            editorSettings_.alwaysShowColliders = showGameColliders_;
            editorSettings_.save();
            refreshEditorSettings();
            if (gameCollidersMenuItem_) {
                gameCollidersMenuItem_->setItemChecked(showGameColliders_);
            }
        } else if (id == "editor.settings") {
            openEditorSettings();
        } else if (id == "help.about") {
            setStatus("LegacyEngine — 3D scene editor with Luau scripting. MyGUI workspace.");
        }
    }

    void openProjectSettings(bool layers) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before editing project settings.");
            return;
        }
        if (assets_.root.empty()) {
            setStatus("Open a project before editing project settings.");
            return;
        }
        showLayerSettings_ = layers;
        inputSettingsPanel_->setVisible(false);
        editorSettingsPanel_->setVisible(false);
        projectSettingsPanel_->setVisible(true);
        tagSettingsPanel_->setVisible(!layers);
        layerSettingsPanel_->setVisible(layers);
        projectSettingsTitle_->setCaption(layers ? "PROJECT SETTINGS — LAYERS"
                                                 : "PROJECT SETTINGS — TAGS");
        if (layers) {
            refreshLayerSettings();
        } else {
            refreshTagSettings();
        }
    }

    void showTagSettings(MyGUI::Widget*) {
        openProjectSettings(false);
    }

    void syncInputBindingsToRuntime() {
        auto& input = playRuntime_.input();
        input.buttons.clear();
        input.alternatives.clear();
        for (const auto& [name, slots] : inputBindings_) {
            input.buttons[name] = slots[0];
            input.alternatives[name] = {slots[1], slots[2]};
        }
    }

    void loadInputBindings() {
        inputBindings_.clear();
        if (assets_.root.empty()) {
            syncInputBindingsToRuntime();
            refreshInputSettings();
            return;
        }
        try {
            inputBindings_ = InputBindings::load(assets_);
        } catch (const std::exception& error) {
            setStatus(std::string("Could not load Input Settings: ") + error.what());
        }
        syncInputBindingsToRuntime();
        refreshInputSettings();
    }

    bool persistInputBindings(const InputBindings::Bindings& bindings) {
        try {
            InputBindings::save(assets_, bindings);
            inputBindings_ = bindings;
            syncInputBindingsToRuntime();
            refreshInputSettings();
            return true;
        } catch (const std::exception& error) {
            setStatus(std::string("Could not save Input Settings: ") + error.what());
            return false;
        }
    }

    void openInputSettings() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before editing Input Settings.");
            return;
        }
        if (assets_.root.empty()) {
            setStatus("Open a project before editing Input Settings.");
            return;
        }
        projectSettingsPanel_->setVisible(false);
        editorSettingsPanel_->setVisible(false);
        waitingInputBinding_.clear();
        inputSettingsPanel_->setVisible(true);
        loadInputBindings();
    }

    void closeInputSettings(MyGUI::Widget*) {
        waitingInputBinding_.clear();
        inputSettingsPanel_->setVisible(false);
        refreshInputSettings();
    }

    void refreshInputSettings() {
        if (!inputBindingsList_) {
            return;
        }
        ignoreInputSettingsChange_ = true;
        inputBindingRows_.clear();
        inputBindingsList_->removeAllItems();
        for (const auto& [name, slots] : inputBindings_) {
            (void)slots;
            inputBindingRows_.push_back(name);
            inputBindingsList_->addItem(MyGUI::UString(name));
        }
        auto selected =
            std::find(inputBindingRows_.begin(), inputBindingRows_.end(), selectedInputBinding_);
        if (selected == inputBindingRows_.end()) {
            selectedInputBinding_.clear();
        } else {
            inputBindingsList_->setIndexSelected(
                static_cast<std::size_t>(selected - inputBindingRows_.begin()));
        }
        const auto binding = inputBindings_.find(selectedInputBinding_);
        const bool hasSelection = binding != inputBindings_.end();
        if (hasSelection) {
            inputBindingNameEdit_->setCaption(selectedInputBinding_);
        } else if (inputBindingNameEdit_) {
            inputBindingNameEdit_->setCaption("");
        }
        inputBindingRenameButton_->setEnabled(hasSelection);
        inputBindingRemoveButton_->setEnabled(hasSelection);
        inputBindingClearButton_->setEnabled(hasSelection);
        for (std::size_t slot = 0; slot < inputBindingCaptureButtons_.size(); ++slot) {
            const std::string label = hasSelection ? InputBindings::label(binding->second[slot])
                                                   : std::string("Unassigned");
            inputBindingCaptureButtons_[slot]->setCaption("Slot " + std::to_string(slot + 1) +
                                                          " — " + label);
            inputBindingCaptureButtons_[slot]->setEnabled(hasSelection);
        }
        if (waitingInputBinding_.empty()) {
            inputSettingsHint_->setCaption(
                "Select a slot to bind. Press a key, mouse button, or gamepad button. Escape cancels.");
        } else {
            inputSettingsHint_->setCaption(
                "Press a key, mouse button, or gamepad button for Slot " +
                std::to_string(waitingInputSlot_ + 1) + ". Escape cancels.");
        }
        ignoreInputSettingsChange_ = false;
    }

    void onInputBindingSelection(MyGUI::ListBox*, std::size_t index) {
        if (ignoreInputSettingsChange_ || index >= inputBindingRows_.size()) {
            return;
        }
        selectedInputBinding_ = inputBindingRows_[index];
        refreshInputSettings();
    }

    void onAddInputBinding(MyGUI::Widget*) {
        const std::string name = inputBindingNameEdit_->getCaption().asUTF8();
        if (!InputBindings::validName(name) || inputBindings_.count(name) ||
            inputBindings_.size() >= 256) {
            setStatus("Input name is invalid, duplicated, or the 256-action limit was reached.");
            return;
        }
        auto updated = inputBindings_;
        updated[name] = {0, 0, 0};
        if (persistInputBindings(updated)) {
            selectedInputBinding_ = name;
            refreshInputSettings();
            setStatus("Added input action " + name + ".");
        }
    }

    void onRenameInputBinding(MyGUI::Widget*) {
        const std::string name = inputBindingNameEdit_->getCaption().asUTF8();
        if (selectedInputBinding_.empty() || !InputBindings::validName(name) ||
            (inputBindings_.count(name) && name != selectedInputBinding_)) {
            setStatus("Input name is invalid or already exists.");
            return;
        }
        if (name == selectedInputBinding_) {
            return;
        }
        auto updated = inputBindings_;
        const auto existing = updated.find(selectedInputBinding_);
        if (existing == updated.end()) {
            return;
        }
        const auto slots = existing->second;
        updated.erase(existing);
        updated[name] = slots;
        if (persistInputBindings(updated)) {
            selectedInputBinding_ = name;
            refreshInputSettings();
            setStatus("Renamed input action to " + name + ".");
        }
    }

    void onRemoveInputBinding(MyGUI::Widget*) {
        if (selectedInputBinding_.empty()) {
            return;
        }
        auto updated = inputBindings_;
        updated.erase(selectedInputBinding_);
        if (persistInputBindings(updated)) {
            selectedInputBinding_.clear();
            refreshInputSettings();
            setStatus("Removed input action.");
        }
    }

    void onCaptureInputBinding(MyGUI::Widget* sender) {
        if (selectedInputBinding_.empty() || playRuntime_.active()) {
            return;
        }
        for (std::size_t slot = 0; slot < inputBindingCaptureButtons_.size(); ++slot) {
            if (sender == inputBindingCaptureButtons_[slot]) {
                waitingInputBinding_ = selectedInputBinding_;
                waitingInputSlot_ = static_cast<int>(slot);
                refreshInputSettings();
                return;
            }
        }
    }

    bool captureInputBinding(const SDL_Event& event) {
        if (waitingInputBinding_.empty()) {
            return false;
        }
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            waitingInputBinding_.clear();
            refreshInputSettings();
            return false;
        }
        int code = -1;
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
                waitingInputBinding_.clear();
                refreshInputSettings();
                return true;
            }
            if (event.key.scancode != SDL_SCANCODE_UNKNOWN) {
                code = static_cast<int>(event.key.scancode);
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button > 0 &&
                   event.button.button < 9) {
            code = InputState::mouseCode + event.button.button;
        } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                   event.gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            code = InputState::gamepadCode + event.gbutton.button;
        }
        if (code >= 0) {
            auto updated = inputBindings_;
            const auto found = updated.find(waitingInputBinding_);
            if (found != updated.end() && waitingInputSlot_ >= 0 && waitingInputSlot_ < 3) {
                found->second[std::size_t(waitingInputSlot_)] = code;
                selectedInputBinding_ = waitingInputBinding_;
                waitingInputBinding_.clear();
                if (persistInputBindings(updated)) {
                    setStatus("Updated input binding.");
                }
            } else {
                waitingInputBinding_.clear();
                refreshInputSettings();
            }
            return true;
        }
        return event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP ||
               event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
               event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
               event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
               event.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
    }

    void onClearInputBinding(MyGUI::Widget*) {
        const auto found = inputBindings_.find(selectedInputBinding_);
        if (found == inputBindings_.end()) {
            return;
        }
        auto updated = inputBindings_;
        updated[selectedInputBinding_][std::size_t(std::clamp(waitingInputSlot_, 0, 2))] = 0;
        if (persistInputBindings(updated)) {
            setStatus("Cleared the selected input slot.");
        }
    }

    void refreshEditorSettings() {
        if (!editorSettingsPanel_) {
            return;
        }
        gridVisibleButton_->setCaption(gridSettings_.visible ? "Show Grid: On" : "Show Grid: Off");
        gameCollidersButton_->setCaption(showGameColliders_ ? "Always Show Colliders: On"
                                                            : "Always Show Colliders: Off");
        instancingButton_->setCaption(editorSettings_.gpuInstancing ? "GPU Instancing: On"
                                                                    : "GPU Instancing: Off");
        gridCellsEdit_->setCaption(std::to_string(gridSettings_.cells));
        gridSpacingEdit_->setCaption(numberText(gridSettings_.spacing));
        gridPlaneCombo_->setIndexSelected(static_cast<std::size_t>(gridSettings_.plane));
        const float positions[]{
            gridSettings_.position.x, gridSettings_.position.y, gridSettings_.position.z};
        const float colors[]{gridSettings_.color.x, gridSettings_.color.y, gridSettings_.color.z};
        for (std::size_t i = 0; i < 3; ++i) {
            gridPositionEdits_[i]->setCaption(numberText(positions[i]));
            gridColorEdits_[i]->setCaption(numberText(colors[i]));
        }
        scrollZoomSpeedEdit_->setCaption(numberText(scrollZoomSpeed_));
        autosaveSecondsEdit_->setCaption(std::to_string(editorSettings_.autosaveSeconds));
        if (gameCollidersMenuItem_) {
            gameCollidersMenuItem_->setItemChecked(showGameColliders_);
        }
    }

    void openEditorSettings() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before changing editor settings.");
            return;
        }
        projectSettingsPanel_->setVisible(false);
        inputSettingsPanel_->setVisible(false);
        editorSettingsPanel_->setVisible(true);
        refreshEditorSettings();
    }

    void closeEditorSettings(MyGUI::Widget*) {
        editorSettingsPanel_->setVisible(false);
    }

    void onToggleEditorSetting(MyGUI::Widget* sender) {
        if (sender == gridVisibleButton_) {
            gridSettings_.visible = !gridSettings_.visible;
            editorSettings_.grid.visible = gridSettings_.visible;
        } else if (sender == gameCollidersButton_) {
            showGameColliders_ = !showGameColliders_;
            editorSettings_.alwaysShowColliders = showGameColliders_;
        } else if (sender == instancingButton_) {
            editorSettings_.gpuInstancing = !editorSettings_.gpuInstancing;
            renderer_.gpuInstancing = editorSettings_.gpuInstancing;
        }
        editorSettings_.save();
        refreshEditorSettings();
    }

    void onApplyEditorSettings(MyGUI::Widget*) {
        try {
            GridSettings grid = gridSettings_;
            std::size_t used = 0;
            const auto cells = gridCellsEdit_->getCaption().asUTF8();
            grid.cells = std::stoi(cells, &used);
            if (used != cells.size()) {
                throw std::runtime_error("Grid cells must be a whole number.");
            }
            const auto plane = gridPlaneCombo_->getIndexSelected();
            if (plane == MyGUI::ITEM_NONE || plane > 2) {
                throw std::runtime_error("Choose a grid plane.");
            }
            grid.plane = static_cast<int>(plane);
            auto readFloat = [](MyGUI::EditBox* edit, const char* name) {
                const auto text = edit->getCaption().asUTF8();
                std::size_t parsed = 0;
                const float value = std::stof(text, &parsed);
                if (parsed != text.size() || !std::isfinite(value)) {
                    throw std::runtime_error(std::string("Invalid ") + name + ".");
                }
                return value;
            };
            grid.spacing = readFloat(gridSpacingEdit_, "grid spacing");
            grid.position = {readFloat(gridPositionEdits_[0], "grid X position"),
                             readFloat(gridPositionEdits_[1], "grid Y position"),
                             readFloat(gridPositionEdits_[2], "grid Z position")};
            grid.color = {readFloat(gridColorEdits_[0], "grid red value"),
                          readFloat(gridColorEdits_[1], "grid green value"),
                          readFloat(gridColorEdits_[2], "grid blue value")};
            const float zoomSpeed = readFloat(scrollZoomSpeedEdit_, "scroll zoom speed");
            const auto autosaveText = autosaveSecondsEdit_->getCaption().asUTF8();
            used = 0;
            const int autosave = std::stoi(autosaveText, &used);
            if (used != autosaveText.size() || autosave < 0 || autosave > 3600) {
                throw std::runtime_error(
                    "Autosave delay must be an integer from 0 to 3600 seconds.");
            }
            if (!grid.valid()) {
                throw std::runtime_error("Grid settings are outside their valid ranges.");
            }
            if (zoomSpeed < .1f || zoomSpeed > 5.f) {
                throw std::runtime_error("Scroll zoom speed must be from 0.1 to 5.");
            }
            gridSettings_ = grid;
            scrollZoomSpeed_ = zoomSpeed;
            editorSettings_.grid = grid;
            editorSettings_.scrollZoomSpeed = zoomSpeed;
            editorSettings_.autosaveSeconds = autosave;
            editorSettings_.alwaysShowColliders = showGameColliders_;
            editorSettings_.save();
            renderer_.gpuInstancing = editorSettings_.gpuInstancing;
            refreshEditorSettings();
            setStatus("Editor settings saved.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    static std::filesystem::path gameExportSettingsPath(const std::filesystem::path& root) {
        const auto projectRoot = root.filename() == "Assets" ? root.parent_path() : root;
        return projectRoot / "Settings" / "Export.json";
    }

    void loadGameExportSettings() {
        if (exportSettingsRoot_ == assets_.root) {
            refreshGameExportPanel();
            return;
        }
        exportSettingsRoot_ = assets_.root;
        gameExportSettings_ = {};
        gameExportSettings_.version = "1.0.0";
        gameExportSettings_.chunkMiB = 1;
        exportStatus_.clear();
        exportError_.clear();
        const char* basePath = SDL_GetBasePath();
        if (basePath) {
#ifdef _WIN32
            gameExportSettings_.player =
                (std::filesystem::u8path(basePath) / "LegacyPlayer.exe").string();
#else
            gameExportSettings_.player =
                (std::filesystem::u8path(basePath) / "LegacyPlayer").string();
#endif
        }
        try {
            if (!assets_.root.empty()) {
                const auto file = gameExportSettingsPath(assets_.root);
                if (std::filesystem::exists(file)) {
                    const auto data = readJsonFile(file, 32768);
                    if (data.at("version") != 1) {
                        throw std::runtime_error("Unsupported export settings version");
                    }
                    auto read = [&](const char* key, std::size_t limit, const char* fallback = "") {
                        const auto value = data.value(key, std::string(fallback));
                        if (value.size() >= limit || value.find('\0') != std::string::npos) {
                            throw std::runtime_error(std::string("Invalid export setting: ") + key);
                        }
                        return value;
                    };
                    gameExportSettings_.name = read("name", 65);
                    gameExportSettings_.company = read("company", 257);
                    gameExportSettings_.version = read("gameVersion", 33, "1.0.0");
                    gameExportSettings_.description = read("description", 1025);
                    gameExportSettings_.copyright = read("copyright", 1025);
                    gameExportSettings_.icon = read("icon", 4097);
                    gameExportSettings_.output = read("output", 4097);
                    gameExportSettings_.startLevel = read("startScene", 129);
                    const int chunk = data.value("chunkMiB", 1);
                    if (chunk < 1 || chunk > 64 ||
                        (!gameExportSettings_.startLevel.empty() &&
                         !LevelSystem::validName(gameExportSettings_.startLevel))) {
                        throw std::runtime_error("Invalid export settings values");
                    }
                    gameExportSettings_.chunkMiB = static_cast<unsigned>(chunk);
                    gameExportSettings_.debugMode = data.value("debugMode", false);
                }
            }
        } catch (const std::exception& error) {
            exportError_ = std::string("Cannot load export settings: ") + error.what();
        }
        refreshGameExportPanel();
    }

    void saveGameExportSettings() {
        if (assets_.root.empty()) {
            return;
        }
        const Json data{{"version", 1},
                        {"name", gameExportSettings_.name},
                        {"company", gameExportSettings_.company},
                        {"gameVersion", gameExportSettings_.version},
                        {"description", gameExportSettings_.description},
                        {"copyright", gameExportSettings_.copyright},
                        {"icon", gameExportSettings_.icon},
                        {"output", gameExportSettings_.output},
                        {"startScene", gameExportSettings_.startLevel},
                        {"chunkMiB", gameExportSettings_.chunkMiB},
                        {"debugMode", gameExportSettings_.debugMode}};
        writeJsonFile(gameExportSettingsPath(assets_.root), data);
        exportSettingsRoot_ = assets_.root;
        exportSettingsDirty_ = false;
        exportError_.clear();
    }

    void updateGameExportStatusLabel() {
        if (!exportStatusLabel_) {
            return;
        }
        const std::string message =
            !exportError_.empty() ? exportError_
            : !exportStatus_.empty()
                ? exportStatus_
                : "Use a matching native LegacyPlayer template. Existing output folders are never overwritten; Debug Mode adds a read-only console on the backtick key.";
        exportStatusLabel_->setCaption(message);
    }

    void onGameExportFormChange(MyGUI::EditBox*) {
        if (ignoreExportSettingsChange_) {
            return;
        }
        exportSettingsDirty_ = true;
        exportSettingsEditedAt_ = std::chrono::steady_clock::now();
        exportError_.clear();
        updateGameExportStatusLabel();
    }

    void onGameExportSceneChange(MyGUI::ComboBox*, std::size_t) {
        if (ignoreExportSettingsChange_) {
            return;
        }
        exportSettingsDirty_ = true;
        exportSettingsEditedAt_ = std::chrono::steady_clock::now();
        exportError_.clear();
        updateGameExportStatusLabel();
    }

    void pollGameExportSettings() {
        if (!exportSettingsDirty_ || !gameExportPanel_->getVisible() || exportJob_.valid() ||
            exportPicker_.pending() ||
            std::chrono::steady_clock::now() - exportSettingsEditedAt_ <
                std::chrono::milliseconds(500)) {
            return;
        }
        exportSettingsDirty_ = false;
        try {
            gameExportSettings_ = readGameExportForm();
            saveGameExportSettings();
            exportStatus_ = "Export options saved.";
        } catch (const std::exception& error) {
            exportError_ = std::string("Cannot save export settings: ") + error.what();
        }
        updateGameExportStatusLabel();
    }

    GameExport::Settings readGameExportForm() {
        auto settings = gameExportSettings_;
        settings.name = exportNameEdit_->getCaption().asUTF8();
        settings.company = exportCompanyEdit_->getCaption().asUTF8();
        settings.version = exportVersionEdit_->getCaption().asUTF8();
        settings.description = exportDescriptionEdit_->getCaption().asUTF8();
        settings.copyright = exportCopyrightEdit_->getCaption().asUTF8();
        settings.icon = exportIconEdit_->getCaption().asUTF8();
        settings.output = exportOutputEdit_->getCaption().asUTF8();
        settings.player = exportPlayerEdit_->getCaption().asUTF8();
        const std::array<std::pair<const std::string*, std::size_t>, 8> textLimits{
            {{&settings.name, 65},
             {&settings.company, 257},
             {&settings.version, 33},
             {&settings.description, 1025},
             {&settings.copyright, 1025},
             {&settings.icon, 4097},
             {&settings.output, 4097},
             {&settings.player, 4097}}};
        for (const auto& [value, limit] : textLimits) {
            if (value->size() >= limit || value->find(char{}) != std::string::npos) {
                throw std::runtime_error("An export setting exceeds its text limit.");
            }
        }
        const auto chunkText = exportChunkEdit_->getCaption().asUTF8();
        std::size_t parsed = 0;
        const int chunk = std::stoi(chunkText, &parsed);
        if (parsed != chunkText.size() || chunk < 1 || chunk > 64) {
            throw std::runtime_error("Chunk size must be an integer from 1 to 64 MiB.");
        }
        settings.chunkMiB = static_cast<unsigned>(chunk);
        const auto sceneIndex = exportSceneCombo_->getIndexSelected();
        if (sceneIndex == MyGUI::ITEM_NONE || sceneIndex >= exportSceneRows_.size()) {
            settings.startLevel.clear();
        } else {
            settings.startLevel = exportSceneRows_[sceneIndex];
        }
        return settings;
    }

    void refreshGameExportPanel() {
        if (!gameExportPanel_) {
            return;
        }
        const bool wasIgnoringChanges = std::exchange(ignoreExportSettingsChange_, true);
        exportNameEdit_->setCaption(gameExportSettings_.name);
        exportCompanyEdit_->setCaption(gameExportSettings_.company);
        exportVersionEdit_->setCaption(gameExportSettings_.version);
        exportDescriptionEdit_->setCaption(gameExportSettings_.description);
        exportCopyrightEdit_->setCaption(gameExportSettings_.copyright);
        exportIconEdit_->setCaption(gameExportSettings_.icon);
        exportOutputEdit_->setCaption(gameExportSettings_.output);
        exportPlayerEdit_->setCaption(gameExportSettings_.player);
        exportChunkEdit_->setCaption(std::to_string(gameExportSettings_.chunkMiB));
        exportDebugButton_->setCaption(gameExportSettings_.debugMode ? "Debug Mode: On"
                                                                     : "Debug Mode: Off");
        exportSceneRows_.clear();
        exportSceneCombo_->removeAllItems();
        exportSceneRows_.push_back("");
        exportSceneCombo_->addItem("Current Scene");
        if (levels_) {
            for (const auto& name : levels_->names()) {
                exportSceneRows_.push_back(name);
                exportSceneCombo_->addItem(MyGUI::UString(name));
            }
        }
        const auto selected = std::find(
            exportSceneRows_.begin(), exportSceneRows_.end(), gameExportSettings_.startLevel);
        if (selected == exportSceneRows_.end()) {
            gameExportSettings_.startLevel.clear();
            exportSceneCombo_->setIndexSelected(0);
        } else {
            exportSceneCombo_->setIndexSelected(
                static_cast<std::size_t>(selected - exportSceneRows_.begin()));
        }
        exportSettingsDirty_ = false;
        ignoreExportSettingsChange_ = wasIgnoringChanges;
        updateGameExportStatusLabel();
    }

    void openGameExport() {
        if (playRuntime_.active() || exportJob_.valid()) {
            setStatus("Stop Play or wait for the current export before opening Game Export.");
            return;
        }
        if (currentProject_.empty() || !levels_) {
            setStatus("Open a project before exporting a game.");
            return;
        }
        if (projectDialog_.pending() || exportPicker_.pending()) {
            setStatus("Finish the current file picker before opening Game Export.");
            return;
        }
        if (gameExportPanel_->getVisible()) {
            return;
        }
        projectSettingsPanel_->setVisible(false);
        inputSettingsPanel_->setVisible(false);
        editorSettingsPanel_->setVisible(false);
        loadGameExportSettings();
        gameExportPanel_->setVisible(true);
        refreshGameExportPanel();
    }

    void closeGameExport(MyGUI::Widget*) {
        if (!exportJob_.valid()) {
            try {
                gameExportSettings_ = readGameExportForm();
                saveGameExportSettings();
            } catch (const std::exception& error) {
                exportError_ = error.what();
                refreshGameExportPanel();
                setStatus(exportError_);
            }
        }
        gameExportPanel_->setVisible(false);
    }

    void setGameExportFieldsEnabled(bool enabled) {
        const std::array<MyGUI::Widget*, 15> controls{exportNameEdit_,
                                                      exportCompanyEdit_,
                                                      exportVersionEdit_,
                                                      exportDescriptionEdit_,
                                                      exportCopyrightEdit_,
                                                      exportSceneCombo_,
                                                      exportIconEdit_,
                                                      exportOutputEdit_,
                                                      exportPlayerEdit_,
                                                      exportChunkEdit_,
                                                      exportIconBrowseButton_,
                                                      exportOutputBrowseButton_,
                                                      exportPlayerBrowseButton_,
                                                      exportDebugButton_,
                                                      exportStartButton_};
        for (MyGUI::Widget* control : controls) {
            control->setEnabled(enabled);
        }
    }

    void onBrowseGameExportPath(MyGUI::Widget* sender) {
        if (exportJob_.valid() || exportPicker_.pending() || projectDialog_.pending()) {
            return;
        }
        try {
            gameExportSettings_ = readGameExportForm();
            saveGameExportSettings();
        } catch (const std::exception& error) {
            exportError_ = error.what();
            refreshGameExportPanel();
            return;
        }
        int kind = 0;
        bool folder = false;
        const ProjectDialog::Filter* filters = nullptr;
        int filterCount = 0;
#ifdef _WIN32
        static const ProjectDialog::Filter iconFilter[]{{"Icon", "ico"}};
        static const ProjectDialog::Filter playerFilter[]{{"Player", "exe"}};
#else
        static const ProjectDialog::Filter iconFilter[]{{"Icon", "png"}};
        static const ProjectDialog::Filter playerFilter[]{{"Player", "*"}};
#endif
        if (sender == exportIconBrowseButton_) {
            kind = 1;
            filters = iconFilter;
            filterCount = 1;
        } else if (sender == exportOutputBrowseButton_) {
            kind = 2;
            folder = true;
        } else if (sender == exportPlayerBrowseButton_) {
            kind = 3;
            filters = playerFilter;
            filterCount = 1;
        }
        if (!kind) {
            return;
        }
        exportPickerKind_ = kind;
        exportPickerRoot_ = assets_.root;
        exportPicker_.chooseExportPath(window_, folder, filters, filterCount);
        exportStatus_ = "Waiting for the system file picker.";
        exportError_.clear();
        refreshGameExportPanel();
    }

    void pollGameExportPicker() {
        const auto result = exportPicker_.poll();
        if (!result) {
            return;
        }
        const int kind = std::exchange(exportPickerKind_, 0);
        if (kind == 0 || exportPickerRoot_ != assets_.root) {
            return;
        }
        if (!result->error.empty()) {
            exportError_ = result->error;
            refreshGameExportPanel();
            return;
        }
        if (result->path.empty()) {
            exportStatus_ = "Export path selection cancelled.";
            refreshGameExportPanel();
            return;
        }
        if (kind == 1) {
            gameExportSettings_.icon = result->path;
        } else if (kind == 2) {
            gameExportSettings_.output =
                (std::filesystem::u8path(result->path) /
                 (gameExportSettings_.name.empty() ? "Game" : gameExportSettings_.name))
                    .string();
        } else if (kind == 3) {
            gameExportSettings_.player = result->path;
        }
        exportStatus_ = "Export options updated.";
        exportError_.clear();
        try {
            saveGameExportSettings();
        } catch (const std::exception& error) {
            exportError_ = error.what();
        }
        refreshGameExportPanel();
    }

    void onToggleGameExportDebug(MyGUI::Widget*) {
        if (exportJob_.valid() || exportPicker_.pending()) {
            return;
        }
        try {
            gameExportSettings_ = readGameExportForm();
            gameExportSettings_.debugMode = !gameExportSettings_.debugMode;
            saveGameExportSettings();
            exportError_.clear();
            refreshGameExportPanel();
        } catch (const std::exception& error) {
            exportError_ = error.what();
            refreshGameExportPanel();
        }
    }

    void onStartGameExport(MyGUI::Widget*) {
        if (exportJob_.valid() || playRuntime_.active()) {
            return;
        }
        if (currentProject_.empty() || !levels_) {
            exportError_ = "Open a project before exporting a game.";
            refreshGameExportPanel();
            return;
        }
        if (projectDialog_.pending() || exportPicker_.pending() || levels_->busy()) {
            exportError_ = "Finish the current file or level operation before exporting.";
            refreshGameExportPanel();
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (projectDirty() && !saveProject()) {
            refreshGameExportPanel();
            return;
        }
        try {
            const auto uiSettings = readGameExportForm();
            gameExportSettings_ = uiSettings;
            saveGameExportSettings();
            levels_->saveCurrent(world_, reservedSource_, camera_);
            refreshLevelList();

            auto settings = uiSettings;
            const std::string selectedScene = uiSettings.startLevel;
            settings.startLevel = selectedScene.empty() ? levels_->current() : selectedScene;
            GameExport::validate(settings);

            std::string scene;
            if (selectedScene.empty()) {
                scene = ProjectIO::encode(world_, reservedSource_, camera_, meshes_, "Assets");
            } else {
                World loaded;
                std::string source, error;
                OrbitCamera pose;
                const auto scenePath = assets_.resolve(LevelSystem::path(selectedScene));
                if (!ProjectIO::load(scenePath.string(), loaded, source, pose, meshes_, error)) {
                    throw std::runtime_error(error.empty() ? "Could not load the selected scene."
                                                           : error);
                }
                scene = ProjectIO::encode(loaded, source, pose, meshes_, "Assets");
            }
            const char* basePath = SDL_GetBasePath();
            if (!basePath) {
                throw std::runtime_error("Cannot locate the LegacyEngine data folder.");
            }
            const auto engineData = std::filesystem::u8path(basePath) / "data";
            const auto assets = assets_;
            exportJobRoot_ = assets_.root;
            exportJob_ = std::async(std::launch::async,
                                    [settings, assets, scene = std::move(scene), engineData] {
                                        GameExport::build(settings, assets, scene, engineData);
                                        return std::string("Exported to ") + settings.output;
                                    });
            exportStatus_ = "Exporting game package...";
            exportError_.clear();
            setRuntimeEditingEnabled(false);
            playButton_->setEnabled(false);
            setGameExportFieldsEnabled(false);
            refreshGameExportPanel();
        } catch (const std::exception& error) {
            exportError_ = error.what();
            setRuntimeEditingEnabled(true);
            updatePlaybackControls();
            setGameExportFieldsEnabled(true);
            refreshGameExportPanel();
            setStatus(exportError_);
        }
    }

    void pollGameExportJob() {
        if (!exportJob_.valid() ||
            exportJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        try {
            const auto result = exportJob_.get();
            if (exportJobRoot_ == assets_.root) {
                exportStatus_ = result;
                exportError_.clear();
                setStatus(result);
            }
        } catch (const GameExport::PathConflicts& error) {
            exportError_ = error.what();
            exportStatus_.clear();
            setStatus("Game export stopped: resolve the reported asset path conflicts and retry.");
        } catch (const std::exception& error) {
            exportError_ = error.what();
            exportStatus_.clear();
            setStatus(std::string("Game export failed: ") + error.what());
        }
        setRuntimeEditingEnabled(true);
        updatePlaybackControls();
        setGameExportFieldsEnabled(true);
        refreshGameExportPanel();
    }

    void showLayerSettings(MyGUI::Widget*) {
        openProjectSettings(true);
    }

    void closeProjectSettings(MyGUI::Widget*) {
        projectSettingsPanel_->setVisible(false);
    }

    void refreshTagSettings() {
        ignoreSettingsChange_ = true;
        tagSettingsList_->removeAllItems();
        for (const auto& name : TagSettings::names) {
            tagSettingsList_->addItem(MyGUI::UString(name));
        }
        if (!TagSettings::names.empty()) {
            selectedTagIndex_ =
                std::clamp(selectedTagIndex_, 0, int(TagSettings::names.size()) - 1);
            tagSettingsList_->setIndexSelected(static_cast<std::size_t>(selectedTagIndex_));
            tagNameEdit_->setCaption(selectedTagIndex_ ? TagSettings::names[selectedTagIndex_]
                                                       : "");
        }
        renameTagButton_->setEnabled(selectedTagIndex_ > 0);
        deleteTagButton_->setEnabled(selectedTagIndex_ > 0);
        ignoreSettingsChange_ = false;
    }

    void onTagSettingsSelection(MyGUI::ListBox*, std::size_t index) {
        if (ignoreSettingsChange_ || index >= TagSettings::names.size()) {
            return;
        }
        selectedTagIndex_ = static_cast<int>(index);
        tagNameEdit_->setCaption(index ? TagSettings::names[index] : "");
        renameTagButton_->setEnabled(index > 0);
        deleteTagButton_->setEnabled(index > 0);
    }

    void saveTagSettings() {
        tagSettings_.save(assets_);
        if (!tagSettings_.error.empty()) {
            setStatus(tagSettings_.error);
        }
        refreshTagSettings();
        refreshInspector(true);
    }

    void onAddTag(MyGUI::Widget*) {
        const std::string name = tagNameEdit_->getCaption().asUTF8();
        if (!TagSettings::valid(name) || TagSettings::contains(name) ||
            TagSettings::names.size() >= 129) {
            setStatus("Tag name is invalid, duplicated, or the 128-tag limit was reached.");
            return;
        }
        TagSettings::names.push_back(name);
        selectedTagIndex_ = int(TagSettings::names.size()) - 1;
        saveTagSettings();
        if (tagSettings_.error.empty()) {
            setStatus("Added tag " + name + ".");
        }
    }

    void onRenameTag(MyGUI::Widget*) {
        if (selectedTagIndex_ <= 0 || selectedTagIndex_ >= int(TagSettings::names.size())) {
            setStatus("Select a user-defined tag to rename.");
            return;
        }
        const std::string name = tagNameEdit_->getCaption().asUTF8();
        const std::string old = TagSettings::names[std::size_t(selectedTagIndex_)];
        if (!TagSettings::valid(name) || (TagSettings::contains(name) && name != old)) {
            setStatus("Tag name is invalid or already exists.");
            return;
        }
        if (name == old) {
            return;
        }
        history_->commit(world_, selected_);
        TagSettings::names[std::size_t(selectedTagIndex_)] = name;
        world_.each<ObjectTag>([&](Entity, ObjectTag& tag) {
            if (tag.value == old) {
                tag.value = name;
            }
        });
        history_->commit(world_, selected_);
        saveTagSettings();
        hierarchyDirty_ = true;
        if (tagSettings_.error.empty()) {
            setStatus("Renamed tag " + old + " to " + name + ".");
        }
    }

    void onDeleteTag(MyGUI::Widget*) {
        if (selectedTagIndex_ <= 0 || selectedTagIndex_ >= int(TagSettings::names.size())) {
            setStatus("Untagged is built-in and cannot be deleted.");
            return;
        }
        const std::string old = TagSettings::names[std::size_t(selectedTagIndex_)];
        history_->commit(world_, selected_);
        world_.each<ObjectTag>([&](Entity, ObjectTag& tag) {
            if (tag.value == old) {
                tag.value = "Untagged";
            }
        });
        TagSettings::names.erase(TagSettings::names.begin() + selectedTagIndex_);
        selectedTagIndex_ = std::max(0, selectedTagIndex_ - 1);
        history_->commit(world_, selected_);
        saveTagSettings();
        hierarchyDirty_ = true;
        if (tagSettings_.error.empty()) {
            setStatus("Deleted tag " + old + ".");
        }
    }

    void refreshLayerCollisionMatrix() {
        if (!layerCollisionMatrixScroll_) {
            return;
        }
        for (auto* oldWidget : layerCollisionWidgets_) {
            if (oldWidget) {
                gui_.destroyWidget(oldWidget);
            }
        }
        layerCollisionWidgets_.clear();

        std::vector<int> named;
        for (int i = 0; i < 32; ++i) {
            if (!LayerSettings::names[std::size_t(i)].empty()) {
                named.push_back(i);
            }
        }

        constexpr int rowLabelWidth = 142;
        constexpr int columnWidth = 82;
        constexpr int headerHeight = 30;
        constexpr int rowHeight = 27;
        const int canvasWidth = rowLabelWidth + int(named.size()) * columnWidth + 8;
        const int canvasHeight = headerHeight + int(named.size()) * rowHeight + 4;

        for (std::size_t column = 0; column < named.size(); ++column) {
            const int layer = named[column];
            std::string caption = std::to_string(layer) + " ";
            const auto& layerName = LayerSettings::names[std::size_t(layer)];
            caption += layerName.substr(0, std::min<std::size_t>(8, layerName.size()));
            auto* header = label(layerCollisionMatrixScroll_,
                                 caption.c_str(),
                                 rowLabelWidth + int(column) * columnWidth,
                                 3,
                                 columnWidth,
                                 headerHeight - 4,
                                 MyGUI::Colour(.72f, .80f, .90f, 1),
                                 MyGUI::Align::Center | MyGUI::Align::VCenter);
            layerCollisionWidgets_.push_back(header);
        }

        for (std::size_t row = 0; row < named.size(); ++row) {
            const int rowLayer = named[row];
            const int y = headerHeight + int(row) * rowHeight;
            const std::string rowCaption =
                std::to_string(rowLayer) + "  " + LayerSettings::names[std::size_t(rowLayer)];
            auto* rowLabel = label(layerCollisionMatrixScroll_,
                                   rowCaption.c_str(),
                                   4,
                                   y,
                                   rowLabelWidth - 8,
                                   rowHeight - 3,
                                   MyGUI::Colour(.76f, .82f, .91f, 1));
            layerCollisionWidgets_.push_back(rowLabel);

            for (std::size_t column = 0; column < named.size(); ++column) {
                const int columnLayer = named[column];
                auto* cell = widget<MyGUI::Button>(layerCollisionMatrixScroll_,
                                                   "CheckBox",
                                                   rowLabelWidth + int(column) * columnWidth +
                                                       (columnWidth - 23) / 2,
                                                   y + 1,
                                                   23,
                                                   21);
                cell->setStateSelected(LayerSettings::collide(rowLayer, columnLayer));
                cell->setUserData(LayerCollisionBinding{rowLayer, columnLayer});
                cell->eventMouseButtonClick +=
                    MyGUI::newDelegate(this, &MyGuiEditorApp::onToggleLayerCollision);
                layerCollisionWidgets_.push_back(cell);
            }
        }
        layerCollisionMatrixScroll_->setCanvasSize(canvasWidth, canvasHeight);
    }

    void refreshLayerSettings() {
        ignoreSettingsChange_ = true;
        layerSettingsList_->removeAllItems();
        std::vector<int> named;
        for (int i = 0; i < 32; ++i) {
            if (LayerSettings::names[std::size_t(i)].empty()) {
                continue;
            }
            named.push_back(i);
            layerSettingsList_->addItem(LayerSettings::names[std::size_t(i)], MyGUI::Any(i));
        }
        if (!named.empty()) {
            if (std::find(named.begin(), named.end(), selectedLayerIndex_) == named.end()) {
                selectedLayerIndex_ = named.front();
            }
            const auto selected = std::find(named.begin(), named.end(), selectedLayerIndex_);
            const std::size_t selectedIndex = static_cast<std::size_t>(selected - named.begin());
            layerSettingsList_->setIndexSelected(selectedIndex);
            layerNameEdit_->setCaption(LayerSettings::names[std::size_t(selectedLayerIndex_)]);
        }
        deleteLayerButton_->setEnabled(selectedLayerIndex_ > 0);
        refreshLayerCollisionMatrix();
        ignoreSettingsChange_ = false;
    }

    void onLayerSettingsSelection(MyGUI::ListBox* list, std::size_t index) {
        if (ignoreSettingsChange_ || !list || index >= list->getItemCount()) {
            return;
        }
        const auto* value = list->getItemDataAt<int>(index, false);
        if (!value) {
            return;
        }
        selectedLayerIndex_ = *value;
        layerNameEdit_->setCaption(LayerSettings::names[std::size_t(selectedLayerIndex_)]);
        deleteLayerButton_->setEnabled(selectedLayerIndex_ > 0);
        refreshLayerSettings();
    }

    void onAddLayer(MyGUI::Widget*) {
        const std::string name = layerNameEdit_->getCaption().asUTF8();
        if (name.empty() || name.size() > 64 ||
            std::any_of(
                name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; })) {
            setStatus("Layer name must contain 1–64 printable characters.");
            return;
        }
        if (LayerSettings::find(name) >= 0) {
            setStatus("That layer already exists.");
            return;
        }
        int slot = 1;
        while (slot < 32 && !LayerSettings::names[std::size_t(slot)].empty()) {
            ++slot;
        }
        if (slot == 32) {
            setStatus("Maximum 32 layers.");
            return;
        }
        LayerSettings::resetCollision(slot);
        LayerSettings::names[std::size_t(slot)] = name;
        selectedLayerIndex_ = slot;
        layerSettings_.save(assets_);
        refreshLayerSettings();
        inspectorNeedsRefresh_ = true;
        setStatus(layerSettings_.error.empty() ? "Added layer " + name + "."
                                               : layerSettings_.error);
    }

    void onDeleteLayer(MyGUI::Widget*) {
        const int layer = selectedLayerIndex_;
        if (layer <= 0 || layer >= 32 || LayerSettings::names[std::size_t(layer)].empty()) {
            setStatus("Default is built-in and cannot be deleted.");
            return;
        }
        const std::string name = LayerSettings::names[std::size_t(layer)];
        history_->commit(world_, selected_);
        LayerSettings::resetCollision(layer);
        LayerSettings::names[std::size_t(layer)].clear();
        world_.each<ObjectLayer>([&](Entity, ObjectLayer& value) {
            if (value.value == layer) {
                value.value = 0;
            }
        });
        world_.each<Raycast>([&](Entity, Raycast& value) { value.layerMask &= ~(1u << layer); });
        selectedLayerIndex_ = 0;
        history_->commit(world_, selected_);
        layerSettings_.save(assets_);
        refreshLayerSettings();
        inspectorNeedsRefresh_ = true;
        setStatus(layerSettings_.error.empty() ? "Deleted layer " + name + "."
                                               : layerSettings_.error);
    }

    void onToggleLayerCollision(MyGUI::Widget* cell) {
        if (!cell) {
            return;
        }
        const auto* binding = cell->getUserData<LayerCollisionBinding>(false);
        if (!binding || binding->row < 0 || binding->row >= 32 || binding->column < 0 ||
            binding->column >= 32 || LayerSettings::names[std::size_t(binding->row)].empty() ||
            LayerSettings::names[std::size_t(binding->column)].empty()) {
            return;
        }
        const bool enabled = !LayerSettings::collide(binding->row, binding->column);
        LayerSettings::setCollision(binding->row, binding->column, enabled);
        layerSettings_.save(assets_);
        layerCollisionRefreshPending_ = true;
        setStatus(layerSettings_.error.empty() ? "Updated layer collision matrix."
                                               : layerSettings_.error);
    }

    void refreshScriptList() {
        if (!scriptList_) {
            return;
        }
        const std::string selected = scriptPath_;
        scriptList_->removeAllItems();
        scriptRows_.clear();
        if (assets_.root.empty()) {
            scriptPathLabel_->setCaption("Open a project to browse scripts");
            return;
        }
        try {
            for (const auto& path : assets_.files()) {
                if (!scriptSourcePath(path)) {
                    continue;
                }
                scriptRows_.push_back(path);
                scriptList_->addItem(MyGUI::UString(path));
            }
            const auto found = std::find(scriptRows_.begin(), scriptRows_.end(), selected);
            if (found != scriptRows_.end()) {
                scriptList_->setIndexSelected(
                    static_cast<std::size_t>(found - scriptRows_.begin()));
            } else if (!scriptRows_.empty()) {
                scriptList_->setIndexSelected(0);
            }
            if (scriptRows_.empty()) {
                scriptDiagnostics_->setCaption("No Luau scripts in this project.");
            }
        } catch (const std::exception& error) {
            scriptDiagnostics_->setCaption(error.what());
            setStatus(error.what());
        }
    }

    void onScriptSelection(MyGUI::ListBox*, std::size_t index) {
        if (index >= scriptRows_.size()) {
            return;
        }
        selectedAsset_ = scriptRows_[index];
    }

    int askUnsavedScript() {
        SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Save"},
            {0, 2, "Discard"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
        };
        SDL_MessageBoxData message{};
        message.flags = SDL_MESSAGEBOX_WARNING;
        message.window = window_;
        message.title = "Unsaved script changes";
        message.message = "Save the current script before opening another one?";
        message.numbuttons = int(std::size(buttons));
        message.buttons = buttons;
        message.colorScheme = nullptr;
        int button = 0;
        if (!SDL_ShowMessageBox(&message, &button)) {
            return 0;
        }
        return button == 1 ? 1 : button == 2 ? 2 : 0;
    }

    bool resolveScriptBeforeSwitch() {
        if (!scriptDirty_) {
            return true;
        }
        const int decision = askUnsavedScript();
        if (decision == 0) {
            return false;
        }
        if (decision == 1) {
            return saveCurrentScript();
        }
        scriptDirty_ = false;
        ++scriptRevision_;
        ignoreScriptChange_ = true;
        scriptSource_->setCaption(scriptSaved_);
        scriptSource_->setTextCursor(0);
        ignoreScriptChange_ = false;
        scriptPathLabel_->setCaption(scriptPath_);
        scriptDiagnostics_->setCaption("Discarded unsaved script changes.");
        return true;
    }

    bool saveCurrentScript() {
        if (scriptPath_.empty() || assets_.root.empty() || !scriptSource_) {
            setStatus("Open a project script before saving.");
            return false;
        }
        try {
            const std::string source = scriptSource_->getCaption().asUTF8();
            if (source.size() > 64 * 1024) {
                throw std::runtime_error("Script exceeds the 64 KiB runtime limit.");
            }
            const auto path = assets_.resolve(scriptPath_);
            if (!std::filesystem::is_regular_file(path) ||
                std::filesystem::file_size(path) > 64 * 1024) {
                throw std::runtime_error("Script was moved or exceeds the 64 KiB limit.");
            }
            std::ifstream input(path, std::ios::binary);
            if (!input) {
                throw std::runtime_error("Cannot read the script before saving.");
            }
            const std::string disk{std::istreambuf_iterator<char>(input), {}};
            if (disk != scriptSaved_) {
                throw std::runtime_error(
                    "Script changed outside the editor. Copy your edits and reopen before saving.");
            }
            auto temporary = path;
            temporary += ".editor-tmp";
            auto backup = path;
            backup += ".editor-backup";
            if (std::filesystem::exists(temporary) || std::filesystem::exists(backup)) {
                throw std::runtime_error("Resolve the script recovery file before saving.");
            }
            {
                std::ofstream output(temporary, std::ios::binary);
                output.write(source.data(), static_cast<std::streamsize>(source.size()));
                output.close();
                if (!output) {
                    std::filesystem::remove(temporary);
                    throw std::runtime_error("Cannot write the script.");
                }
            }
            std::filesystem::rename(path, backup);
            try {
                std::filesystem::rename(temporary, path);
            } catch (...) {
                std::error_code ignored;
                std::filesystem::rename(backup, path, ignored);
                std::filesystem::remove(temporary, ignored);
                throw;
            }
            scriptSaved_ = source;
            scriptDirty_ = false;
            ++scriptRevision_;
            std::error_code ignored;
            std::filesystem::remove(backup, ignored);
            AssetChanges::publish(assets_.root, scriptPath_);
            scriptPathLabel_->setCaption(scriptPath_);
            scriptDiagnostics_->setCaption("Saved. Check the script to update diagnostics.");
            setStatus("Saved script " + scriptPath_ + ".");
            return true;
        } catch (const std::exception& error) {
            scriptDiagnostics_->setCaption(error.what());
            setStatus(error.what());
            return false;
        }
    }

    void openScript(const std::string& relative) {
        if (relative.empty() || assets_.root.empty() || !scriptSourcePath(relative)) {
            setStatus("Select a Luau script asset first.");
            return;
        }
        if (relative == scriptPath_) {
            panelVisible_[3] = true;
            bottomTabs_->setIndexSelected(2);
            relayout();
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        try {
            const auto path = assets_.resolve(relative);
            if (!std::filesystem::is_regular_file(path) ||
                std::filesystem::file_size(path) > 64 * 1024) {
                throw std::runtime_error("Select a Luau asset of at most 64 KiB.");
            }
            std::ifstream input(path, std::ios::binary);
            if (!input) {
                throw std::runtime_error("Cannot read script.");
            }
            std::string source{std::istreambuf_iterator<char>(input), {}};
            if (source.size() > 64 * 1024) {
                throw std::runtime_error("Script exceeds the 64 KiB runtime limit.");
            }
            scriptPath_ = relative;
            scriptSaved_ = source;
            scriptDirty_ = false;
            ++scriptRevision_;
            ignoreScriptChange_ = true;
            scriptSource_->setEditReadOnly(false);
            scriptSource_->setCaption(source);
            scriptSource_->setTextCursor(0);
            ignoreScriptChange_ = false;
            scriptPathLabel_->setCaption(scriptPath_);
            scriptDiagnostics_->setCaption("Not checked");
            scriptStatus_.clear();
            panelVisible_[3] = true;
            bottomTabs_->setIndexSelected(2);
            relayout();
            refreshScriptList();
            setStatus("Opened script " + scriptPath_ + ".");
        } catch (const std::exception& error) {
            scriptDiagnostics_->setCaption(error.what());
            setStatus(error.what());
        }
    }

    void onScriptActivate(MyGUI::ListBox*, std::size_t index) {
        if (index < scriptRows_.size()) {
            openScript(scriptRows_[index]);
        }
    }

    void clearScriptDocument() {
        scriptPath_.clear();
        scriptSaved_.clear();
        scriptDirty_ = false;
        ++scriptRevision_;
        ignoreScriptChange_ = true;
        scriptSource_->setEditReadOnly(true);
        scriptSource_->setCaption("-- Select a Luau script from the list to edit it.");
        scriptSource_->setTextCursor(0);
        ignoreScriptChange_ = false;
        scriptPathLabel_->setCaption("No script open");
        scriptDiagnostics_->setCaption("No diagnostics");
    }

    void onScriptTextChange(MyGUI::EditBox*) {
        if (ignoreScriptChange_ || scriptPath_.empty()) {
            return;
        }
        scriptDirty_ = scriptSource_->getCaption().asUTF8() != scriptSaved_;
        ++scriptRevision_;
        scriptPathLabel_->setCaption(scriptPath_ + (scriptDirty_ ? " *" : ""));
        scriptDiagnostics_->setCaption("Modified; run Check to refresh diagnostics.");
    }

    void onNewScript(MyGUI::Widget*) {
        if (assets_.root.empty()) {
            setStatus("Open a project before creating a script.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        try {
            const std::string base =
                currentFolder_.empty() ? "NewScript" : currentFolder_ + "/NewScript";
            std::string relative = base + ".luau";
            for (unsigned suffix = 2; std::filesystem::exists(assets_.resolve(relative));
                 ++suffix) {
                relative = base + std::to_string(suffix) + ".luau";
            }
            const auto path = assets_.resolve(relative);
            std::ofstream output(path, std::ios::binary);
            if (!output) {
                throw std::runtime_error("Cannot create script file.");
            }
            output << "-- New Luau script\n";
            output.close();
            if (!output) {
                std::filesystem::remove(path);
                throw std::runtime_error("Cannot write the new script.");
            }
            AssetChanges::publish(assets_.root, relative);
            refreshScriptList();
            refreshAssetList();
            openScript(relative);
        } catch (const std::exception& error) {
            scriptDiagnostics_->setCaption(error.what());
            setStatus(error.what());
        }
    }

    void onSaveScript(MyGUI::Widget*) {
        saveCurrentScript();
    }

    void onCheckScript(MyGUI::Widget*) {
        if (scriptPath_.empty() || !scriptSource_) {
            setStatus("Open a script before checking it.");
            return;
        }
        if (scriptCheck_.valid() &&
            scriptCheck_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            scriptDiagnostics_->setCaption("A script check is already running.");
            return;
        }
        const std::string source = scriptSource_->getCaption().asUTF8();
        if (source.size() > 64 * 1024) {
            scriptDiagnostics_->setCaption("Script exceeds the 64 KiB runtime limit.");
            return;
        }
        const std::uint64_t revision = scriptRevision_;
        scriptDiagnostics_->setCaption("Checking Luau syntax...");
        scriptCheck_ = std::async(std::launch::async, [revision, source] {
            return std::make_pair(revision, LuauRuntime::checkSourceOnWorker(source));
        });
    }

    void pollScriptCheck() {
        if (!scriptCheck_.valid() ||
            scriptCheck_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        try {
            auto [revision, diagnostics] = scriptCheck_.get();
            if (revision != scriptRevision_) {
                return;
            }
            if (diagnostics.empty()) {
                scriptDiagnostics_->setCaption("Compile OK");
                scriptStatus_.clear();
            } else {
                const auto& first = diagnostics.front();
                std::string summary = std::to_string(diagnostics.size()) +
                                      " diagnostic(s): " + std::to_string(first.row) + ":" +
                                      std::to_string(first.column) + " " + first.message;
                scriptDiagnostics_->setCaption(summary);
                scriptStatus_ = summary;
            }
        } catch (const std::exception& error) {
            scriptDiagnostics_->setCaption(error.what());
            scriptStatus_ = error.what();
        }
    }

    void onAttachScript(MyGUI::Widget*) {
        if (!world_.alive(selected_) || scriptPath_.empty()) {
            setStatus("Select a scene object and open a script first.");
            return;
        }
        if (scriptDirty_ && !saveCurrentScript()) {
            return;
        }
        try {
            history_->commit(world_, selected_);
            if (!attachScript(world_, selected_, scriptPath_)) {
                setStatus("The script is already attached or cannot be added.");
                return;
            }
            history_->commit(world_, selected_);
            inspectorNeedsRefresh_ = true;
            setStatus("Attached " + scriptPath_ + " to the selected object.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void onFindScriptText(MyGUI::Widget*) {
        if (!scriptSource_ || scriptPath_.empty()) {
            setStatus("Open a script before searching.");
            return;
        }
        const std::string needle = scriptFind_->getCaption().asUTF8();
        if (needle.empty()) {
            setStatus("Enter text in Find before searching.");
            return;
        }
        const std::string source = scriptSource_->getCaption().asUTF8();
        const std::size_t cursor = scriptSource_->getTextCursor();
        std::size_t found = source.find(needle, cursor < source.size() ? cursor : 0);
        if (found == std::string::npos && cursor > 0) {
            found = source.find(needle);
        }
        if (found == std::string::npos) {
            setStatus("No matching text in the current script.");
            return;
        }
        scriptSource_->setTextSelection(found, found + needle.size());
        MyGUI::InputManager::getInstance().setKeyFocusWidget(scriptSource_);
    }

    void refreshConsole() {
        if (!consoleList_) {
            return;
        }
        consoleList_->removeAllItems();
        for (const auto& line : consoleLines_) {
            consoleList_->addItem(MyGUI::UString(line));
        }
        if (consoleList_->getItemCount() > 0) {
            consoleList_->setIndexSelected(consoleList_->getItemCount() - 1);
        }
    }

    void refreshAssetList() {
        if (!assetList_) {
            return;
        }
        assetList_->removeAllItems();
        assetRows_.clear();
        assetDirectoryRows_.clear();
        selectedAsset_.clear();
        if (assets_.root.empty()) {
            assetPathLabel_->setCaption("Assets — open or create a project first");
            assetDetailsLabel_->setCaption("Project assets will appear here.");
            return;
        }
        struct Entry {
            std::string relative, name;
            bool directory = false;
        };
        std::vector<Entry> entries;
        try {
            if (!currentFolder_.empty()) {
                assetRows_.push_back("..");
                assetDirectoryRows_.push_back(true);
                assetList_->addItem("[Up] ..");
            }
            const auto folder =
                currentFolder_.empty() ? assets_.root : assets_.resolve(currentFolder_);
            if (!std::filesystem::is_directory(folder)) {
                currentFolder_.clear();
                refreshAssetList();
                return;
            }
            std::error_code error;
            for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end;
                 it.increment(error)) {
                const auto path = it->path();
                if (std::filesystem::is_symlink(path, error) || error) {
                    error.clear();
                    continue;
                }
                const bool directory = std::filesystem::is_directory(path, error);
                if (error) {
                    error.clear();
                    continue;
                }
                if (!directory && !std::filesystem::is_regular_file(path, error)) {
                    error.clear();
                    continue;
                }
                const auto relative = path.lexically_relative(assets_.root).generic_string();
                assets_.resolve(relative);
                entries.push_back({relative, path.filename().string(), directory});
            }
            std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
                if (a.directory != b.directory) {
                    return a.directory > b.directory;
                }
                std::string left = a.name, right = b.name;
                std::transform(left.begin(), left.end(), left.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                std::transform(right.begin(), right.end(), right.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                return left == right ? a.name < b.name : left < right;
            });
            for (const auto& entry : entries) {
                const std::string caption =
                    (entry.directory ? "[Folder] " : "          ") + entry.name;
                assetRows_.push_back(entry.relative);
                assetDirectoryRows_.push_back(entry.directory);
                assetList_->addItem(MyGUI::UString(caption));
            }
            assetPathLabel_->setCaption(
                currentFolder_.empty() ? "Assets /" : MyGUI::UString("Assets / " + currentFolder_));
            assetDetailsLabel_->setCaption(entries.empty() ? "This folder is empty."
                                                           : "Double-click a folder to open it.");
            if (assetList_->getItemCount() > 0) {
                assetList_->setIndexSelected(0);
            }
        } catch (const std::exception& error) {
            assetPathLabel_->setCaption("Assets — unavailable");
            assetDetailsLabel_->setCaption(error.what());
            setStatus(error.what());
        }
    }

    void onAssetSelection(MyGUI::ListBox*, std::size_t index) {
        if (index >= assetRows_.size()) {
            return;
        }
        selectedAsset_ = assetRows_[index];
        if (selectedAsset_ == "..") {
            assetDetailsLabel_->setCaption("Parent folder");
        } else if (assetDirectoryRows_[index]) {
            assetDetailsLabel_->setCaption("Folder: " + selectedAsset_);
        } else {
            assetDetailsLabel_->setCaption(selectedAsset_);
        }
    }

    void onAssetActivate(MyGUI::ListBox*, std::size_t index) {
        if (index >= assetRows_.size()) {
            return;
        }
        if (assetDirectoryRows_[index]) {
            if (assetRows_[index] == "..") {
                currentFolder_ =
                    std::filesystem::path(currentFolder_).parent_path().generic_string();
            } else {
                currentFolder_ = assetRows_[index];
            }
            refreshAssetList();
        } else {
            selectedAsset_ = assetRows_[index];
            if (scriptSourcePath(selectedAsset_)) {
                openScript(selectedAsset_);
            } else {
                setStatus("Selected asset: " + selectedAsset_);
            }
        }
    }

    void onRefreshAssets(MyGUI::Widget*) {
        refreshAssetList();
        refreshScriptList();
        setStatus("Asset list refreshed.");
    }

    void onNewAssetFolder(MyGUI::Widget*) {
        if (assets_.root.empty()) {
            setStatus("Open or create a project before adding asset folders.");
            return;
        }
        try {
            assets_.createFolder(currentFolder_);
            refreshAssetList();
            setStatus("Created a new asset folder.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void onImportAssets(MyGUI::Widget*) {
        if (assets_.root.empty()) {
            setStatus("Open or create a project before importing assets.");
            return;
        }
        if (projectDialog_.pending()) {
            setStatus("Finish the current file dialog first.");
            return;
        }
        importPending_ = true;
        projectDialog_.showImport(window_);
        setStatus("Choose files to import into the current Assets folder.");
    }

    void onClearConsole(MyGUI::Widget*) {
        consoleLines_.clear();
        refreshConsole();
        setStatus("Console cleared.");
    }

    void openRecentProject(const std::string& path) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before switching projects.");
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus(
                "Wait for the Game Export file operation to finish before switching projects.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (editorMode_ && projectDirty()) {
            const int decision = askUnsaved("Save changes before opening another project?");
            if (decision == 0 || (decision == 1 && !saveProject())) {
                return;
            }
        }
        if (gameExportPanel_->getVisible()) {
            closeGameExport(nullptr);
        }
        projectDialog_.openRecent(path);
    }

    void onSaveAs() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before saving the project as another file.");
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus("Wait for the Game Export file operation to finish before saving as.");
            return;
        }
        if (projectDialog_.pending()) {
            setStatus("Finish the current file dialog first.");
            return;
        }
        if (gameExportPanel_->getVisible()) {
            closeGameExport(nullptr);
        }
        saveAsPending_ = !currentProject_.empty();
        projectDialog_.show(window_, true, currentProject_);
        setStatus(saveAsPending_ ? "Choose a destination for Save Project As."
                                 : "Choose a name and location for the project.");
    }

    void onUndo(MyGUI::Widget*) {
        if (!history_ || !history_->canUndo()) {
            setStatus("Nothing to undo.");
            return;
        }
        history_->commit(world_, selected_);
        if (history_->undo(world_, selected_)) {
            syncHierarchySelection(world_, selected_);
            updateHierarchy(world_);
            refreshHierarchy();
            refreshInspector(true);
            setStatus("Undo.");
        }
    }

    void onRedo(MyGUI::Widget*) {
        if (!history_ || !history_->canRedo()) {
            setStatus("Nothing to redo.");
            return;
        }
        history_->commit(world_, selected_);
        if (history_->redo(world_, selected_)) {
            syncHierarchySelection(world_, selected_);
            updateHierarchy(world_);
            refreshHierarchy();
            refreshInspector(true);
            setStatus("Redo.");
        }
    }

    void onDuplicate(MyGUI::Widget*) {
        duplicateSelected();
    }

    void copySelected() {
        if (!world_.alive(selected_)) {
            setStatus("Select an object before copying.");
            return;
        }
        try {
            clipboard_.copy(world_, selected_);
            setStatus("Copied the selected hierarchy. Paste with Ctrl+V.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void pasteSelected() {
        if (!clipboard_.available()) {
            setStatus("The object clipboard is empty.");
            return;
        }
        try {
            history_->commit(world_, selected_);
            selected_ = clipboard_.paste(world_);
            syncHierarchySelection(world_, selected_);
            updateHierarchy(world_);
            history_->commit(world_, selected_);
            hierarchyDirty_ = true;
            refreshHierarchy();
            refreshInspector(true);
            setStatus("Pasted object hierarchy.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void duplicateSelected() {
        if (!world_.alive(selected_)) {
            setStatus("Select an object before duplicating.");
            return;
        }
        try {
            history_->commit(world_, selected_);
            selected_ = duplicateLevelObject(world_, selected_);
            syncHierarchySelection(world_, selected_);
            updateHierarchy(world_);
            history_->commit(world_, selected_);
            hierarchyDirty_ = true;
            refreshHierarchy();
            refreshInspector(true);
            setStatus("Duplicated the selected hierarchy.");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void createObject(int type, Entity parent = {}) {
        if (!validEditorObjectType(type)) {
            setStatus("Unsupported Create menu selection.");
            return;
        }
        if (parent != Entity{} && (!world_.alive(parent) || !world_.has<Transform>(parent))) {
            setStatus("The selected parent is no longer available.");
            return;
        }
        const Entity previousSelection = selected_;
        history_->commit(world_, selected_);
        Vec3 position = camera_.target;
        position.y += .5f;
        const Entity created = createEditorObject(
            world_, type, position, meshes_[2], meshes_[3], meshes_[4], meshes_[5], meshes_[1]);
        if (!world_.alive(created)) {
            selected_ = previousSelection;
            setStatus("Could not create the requested object.");
            return;
        }
        if (parent != Entity{} && !setParent(world_, created, parent)) {
            destroyHierarchy(world_, created);
            selected_ = previousSelection;
            history_->commit(world_, selected_);
            setStatus("Could not create the object under that parent.");
            return;
        }
        selected_ = created;
        hierarchyRootCollapsed_ = false;
        if (parent != Entity{}) {
            hierarchyCollapsedNodes_.erase(std::remove(hierarchyCollapsedNodes_.begin(),
                                                       hierarchyCollapsedNodes_.end(),
                                                       parent),
                                           hierarchyCollapsedNodes_.end());
        }
        syncHierarchySelection(world_, selected_);
        updateHierarchy(world_);
        history_->commit(world_, selected_);
        hierarchyDirty_ = true;
        refreshHierarchy();
        inspectorNeedsRefresh_ = true;
        setStatus("Created " +
                  (world_.tryGet<ObjectName>(selected_) ? world_.get<ObjectName>(selected_).value
                                                        : std::string("GameObject")) +
                  ".");
    }

    template <typename T> bool addSelectedComponent(const T& value = T{}) {
        if (!world_.alive(selected_) || world_.has<T>(selected_)) {
            return false;
        }
        world_.add(selected_, value);
        return true;
    }

    bool addComponentChoice(int choice) {
        if (choice < 0 || choice >= int(componentChoiceNames().size()) ||
            !world_.alive(selected_)) {
            return false;
        }
        switch (static_cast<ComponentChoice>(choice)) {
        case ComponentChoice::MeshRenderer:
            return addSelectedComponent(MeshRenderer{meshes_[2]});
        case ComponentChoice::Collider:
            return addSelectedComponent(Collider{});
        case ComponentChoice::RigidBody:
            return addSelectedComponent(RigidBody{});
        case ComponentChoice::Camera: {
            Camera camera;
            camera.active = activeCamera(world_) == Entity{};
            return addSelectedComponent(camera);
        }
        case ComponentChoice::DirectionalLight:
            return addSelectedComponent(DirectionalLight{});
        case ComponentChoice::PointLight:
            return addSelectedComponent(PointLight{});
        case ComponentChoice::SpotLight:
            return addSelectedComponent(SpotLight{});
        case ComponentChoice::AudioSource:
            return addSelectedComponent(AudioSource{});
        case ComponentChoice::AudioListener:
            return addSelectedComponent(AudioListener{});
        case ComponentChoice::ParticleSystem:
            return addSelectedComponent(ParticleSystem{});
        case ComponentChoice::LuauScript:
            if (!scriptSourcePath(selectedAsset_) ||
                !attachScript(world_, selected_, selectedAsset_)) {
                setStatus("Select a valid .luau/.lua asset first, then add Luau Script.");
                return false;
            }
            return true;
        case ComponentChoice::Terrain:
            return addSelectedComponent(Terrain{});
        case ComponentChoice::Skybox:
            return addSelectedComponent(Skybox{});
        case ComponentChoice::Fog:
            return addSelectedComponent(Fog{});
        case ComponentChoice::River:
            return addSelectedComponent(River{});
        case ComponentChoice::Water:
            return addSelectedComponent(Water{});
        case ComponentChoice::CloudSystem:
            return addSelectedComponent(CloudSystem{});
        case ComponentChoice::LightShafts:
            return addSelectedComponent(LightShafts{});
        case ComponentChoice::Laser:
            return addSelectedComponent(Laser{});
        case ComponentChoice::Raycast:
            return addSelectedComponent(Raycast{});
        case ComponentChoice::CharacterController:
            return addSelectedComponent(CharacterController{});
        case ComponentChoice::FPSCamera:
            return addSelectedComponent(FPSCamera{});
        case ComponentChoice::TPSCamera:
            return addSelectedComponent(TPSCamera{});
        case ComponentChoice::Timer:
            return addSelectedComponent(Timer{});
        case ComponentChoice::Wind:
            return addSelectedComponent(Wind{});
        case ComponentChoice::Vehicle: {
            const bool added = addSelectedComponent(Vehicle{});
            if (added) {
                Vehicles::createWheelMeshes(world_, selected_, meshes_[3]);
            }
            return added;
        }
        case ComponentChoice::Decal:
            return addSelectedComponent(Decal{});
        case ComponentChoice::CameraEffects:
            return addSelectedComponent(CameraEffects{});
        case ComponentChoice::Animator:
            return addSelectedComponent(Animator{});
        case ComponentChoice::Animation:
            return addSelectedComponent(Animation{});
        case ComponentChoice::NavMeshAgent:
            return addSelectedComponent(NavMeshAgent{});
        case ComponentChoice::NavMeshObstacle:
            return addSelectedComponent(NavMeshObstacle{});
        case ComponentChoice::BoneAttachment:
            return addSelectedComponent(BoneAttachment{});
        case ComponentChoice::Recoil:
            return addSelectedComponent(Recoil{});
        }
        return false;
    }

    bool removeComponentChoice(int choice) {
        if (choice < 0 || choice >= int(componentChoiceNames().size()) ||
            !world_.alive(selected_)) {
            return false;
        }
#define REMOVE_COMPONENT(choiceName, typeName)                                                     \
    case ComponentChoice::choiceName:                                                              \
        if (world_.has<typeName>(selected_)) {                                                     \
            world_.remove<typeName>(selected_);                                                    \
            return true;                                                                           \
        }                                                                                          \
        return false
        switch (static_cast<ComponentChoice>(choice)) {
            REMOVE_COMPONENT(MeshRenderer, MeshRenderer);
            REMOVE_COMPONENT(Collider, Collider);
            REMOVE_COMPONENT(RigidBody, RigidBody);
            REMOVE_COMPONENT(Camera, Camera);
            REMOVE_COMPONENT(DirectionalLight, DirectionalLight);
            REMOVE_COMPONENT(PointLight, PointLight);
            REMOVE_COMPONENT(SpotLight, SpotLight);
            REMOVE_COMPONENT(AudioSource, AudioSource);
            REMOVE_COMPONENT(AudioListener, AudioListener);
            REMOVE_COMPONENT(ParticleSystem, ParticleSystem);
            REMOVE_COMPONENT(LuauScript, LuauScript);
            REMOVE_COMPONENT(Terrain, Terrain);
            REMOVE_COMPONENT(Skybox, Skybox);
            REMOVE_COMPONENT(Fog, Fog);
            REMOVE_COMPONENT(River, River);
            REMOVE_COMPONENT(Water, Water);
            REMOVE_COMPONENT(CloudSystem, CloudSystem);
            REMOVE_COMPONENT(LightShafts, LightShafts);
            REMOVE_COMPONENT(Laser, Laser);
            REMOVE_COMPONENT(Raycast, Raycast);
            REMOVE_COMPONENT(CharacterController, CharacterController);
            REMOVE_COMPONENT(FPSCamera, FPSCamera);
            REMOVE_COMPONENT(TPSCamera, TPSCamera);
            REMOVE_COMPONENT(Timer, Timer);
            REMOVE_COMPONENT(Wind, Wind);
            REMOVE_COMPONENT(Vehicle, Vehicle);
            REMOVE_COMPONENT(Decal, Decal);
            REMOVE_COMPONENT(CameraEffects, CameraEffects);
            REMOVE_COMPONENT(Animator, Animator);
            REMOVE_COMPONENT(Animation, Animation);
            REMOVE_COMPONENT(NavMeshAgent, NavMeshAgent);
            REMOVE_COMPONENT(NavMeshObstacle, NavMeshObstacle);
            REMOVE_COMPONENT(BoneAttachment, BoneAttachment);
            REMOVE_COMPONENT(Recoil, Recoil);
        }
#undef REMOVE_COMPONENT
        return false;
    }

    void onComponentChoice(MyGUI::ComboBox* combo, std::size_t index) {
        if (ignoreInspectorChange_ || index >= combo->getItemCount()) {
            return;
        }
        if (const auto* value = combo->getItemDataAt<int>(index, false)) {
            addComponentSelection_ = std::clamp(*value, 0, int(componentChoiceNames().size()) - 1);
        }
    }

    void onAddComponent(MyGUI::Widget*) {
        try {
            history_->commit(world_, selected_);
            if (!addComponentChoice(addComponentSelection_)) {
                if (status_.find("Select a valid") == std::string::npos) {
                    setStatus("That component already exists or cannot be added here.");
                }
                return;
            }
            history_->commit(world_, selected_);
            inspectorNeedsRefresh_ = true;
            hierarchyDirty_ = true;
            setStatus(std::string("Added ") + componentChoiceNames()[addComponentSelection_] + ".");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void onRemoveComponent(MyGUI::Widget*) {
        try {
            history_->commit(world_, selected_);
            if (!removeComponentChoice(addComponentSelection_)) {
                setStatus(std::string("The selected object does not have ") +
                          componentChoiceNames()[addComponentSelection_] + ".");
                return;
            }
            history_->commit(world_, selected_);
            inspectorNeedsRefresh_ = true;
            hierarchyDirty_ = true;
            setStatus(std::string("Removed ") + componentChoiceNames()[addComponentSelection_] +
                      ".");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void onInspectorEditAccept(MyGUI::EditBox* edit) {
        if (ignoreInspectorChange_ || !edit) {
            return;
        }
        const auto* binding = edit->getUserData<InspectorBinding>(false);
        if (!binding || binding->entity != selected_ || !world_.alive(binding->entity)) {
            return;
        }
        const std::string text = edit->getCaption().asUTF8();
        if (binding->field == InspectorField::Name && binding->axis == 0) {
            history_->commit(world_, selected_);
            world_.add(selected_, ObjectName{text.substr(0, 256)});
            history_->commit(world_, selected_);
            hierarchyDirty_ = true;
            inspectorNeedsRefresh_ = true;
            setStatus("Updated object name.");
            return;
        }
        if (binding->field == InspectorField::Name && binding->axis == 1) {
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                history_->commit(world_, selected_);
                source->clip = text.substr(0, 4096);
                history_->commit(world_, selected_);
                inspectorNeedsRefresh_ = true;
                setStatus("Updated audio clip assignment.");
            }
            return;
        }
        char* end = nullptr;
        const float parsed = std::strtof(text.c_str(), &end);
        while (end && *end && std::isspace(static_cast<unsigned char>(*end))) {
            ++end;
        }
        if (end == text.c_str() || (end && *end) || !std::isfinite(parsed)) {
            inspectorNeedsRefresh_ = true;
            setStatus("Enter a finite numeric value.");
            return;
        }

        history_->commit(world_, selected_);
        const auto axisValue = [&](Vec3& value, float low, float high) {
            const float bounded = std::clamp(parsed, low, high);
            if (binding->axis == 0) {
                value.x = bounded;
            } else if (binding->axis == 1) {
                value.y = bounded;
            } else {
                value.z = bounded;
            }
        };
        bool changed = true;
        switch (binding->field) {
        case InspectorField::Position: {
            Transform local = localTransform(world_, selected_);
            axisValue(local.position, -1000000.f, 1000000.f);
            setLocalTransform(world_, selected_, local);
            updateHierarchy(world_);
            break;
        }
        case InspectorField::Rotation: {
            Transform local = localTransform(world_, selected_);
            Vec3 angles = rotationToEuler(local.rotation);
            axisValue(angles, -360.f, 360.f);
            local.rotation = rotationFromEuler(angles);
            setLocalTransform(world_, selected_, local);
            updateHierarchy(world_);
            break;
        }
        case InspectorField::Scale: {
            Transform local = localTransform(world_, selected_);
            axisValue(local.scale, -100000.f, 100000.f);
            setLocalTransform(world_, selected_, local);
            updateHierarchy(world_);
            break;
        }
        case InspectorField::ColliderSize:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                axisValue(collider->size, .001f, 100000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderCenter:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                axisValue(collider->center, -100000.f, 100000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderFriction:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                collider->friction = std::clamp(parsed, 0.f, 1.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderBounce:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                collider->bounciness = std::clamp(parsed, 0.f, 1.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderRadius:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                collider->radius = std::clamp(parsed, .001f, 100000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderHeight:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                collider->height = std::clamp(parsed, .001f, 100000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::RigidbodyMass:
            if (auto* body = world_.tryGet<RigidBody>(selected_)) {
                body->mass = std::clamp(parsed, 0.f, 1000000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::RigidbodyDrag:
            if (auto* body = world_.tryGet<RigidBody>(selected_)) {
                body->drag = std::clamp(parsed, 0.f, 1000000.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::CameraFov:
            if (auto* camera = world_.tryGet<Camera>(selected_)) {
                camera->fieldOfView = std::clamp(parsed, 1.f, 179.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::CameraNear:
            if (auto* camera = world_.tryGet<Camera>(selected_)) {
                camera->nearClip = std::clamp(parsed, .02f, 1000000.f);
                camera->farClip = std::max(camera->farClip, camera->nearClip + .02f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::CameraFar:
            if (auto* camera = world_.tryGet<Camera>(selected_)) {
                camera->farClip = std::max(parsed, camera->nearClip + .02f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::MeshSpecular:
            if (auto* mesh = world_.tryGet<MeshRenderer>(selected_)) {
                mesh->specular = std::clamp(parsed, 0.f, 1.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::MeshColor:
            if (auto* mesh = world_.tryGet<MeshRenderer>(selected_)) {
                axisValue(mesh->color, 0.f, 1.f);
            } else {
                changed = false;
            }
            break;
        case InspectorField::LightColor:
        case InspectorField::LightIntensity:
        case InspectorField::LightRange:
        case InspectorField::LightInnerAngle:
        case InspectorField::LightOuterAngle: {
            LightSettings* light = world_.tryGet<DirectionalLight>(selected_);
            if (!light) {
                light = world_.tryGet<PointLight>(selected_);
            }
            if (!light) {
                light = world_.tryGet<SpotLight>(selected_);
            }
            if (!light) {
                changed = false;
            } else if (binding->field == InspectorField::LightColor) {
                axisValue(light->color, 0.f, 100.f);
            } else if (binding->field == InspectorField::LightIntensity) {
                light->intensity = std::clamp(parsed, 0.f, 1000.f);
            } else if (binding->field == InspectorField::LightRange) {
                light->range = std::clamp(parsed, .1f, 10000.f);
            } else if (binding->field == InspectorField::LightInnerAngle) {
                light->innerAngle = std::clamp(parsed, 0.f, std::max(0.f, light->outerAngle - .1f));
            } else {
                light->outerAngle = std::clamp(parsed, light->innerAngle + .1f, 85.f);
            }
            break;
        }
        case InspectorField::AudioVolume:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->setVolume(parsed);
            } else {
                changed = false;
            }
            break;
        case InspectorField::AudioPitch:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->setPitch(parsed);
            } else {
                changed = false;
            }
            break;
        case InspectorField::AudioDistance:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->setDistance(parsed);
            } else {
                changed = false;
            }
            break;
        case InspectorField::AudioBlend:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->spatialBlend(parsed);
            } else {
                changed = false;
            }
            break;
        default:
            changed = false;
            break;
        }
        if (changed) {
            history_->commit(world_, selected_);
            inspectorNeedsRefresh_ = true;
            setStatus("Updated inspector property. Undo is available with Ctrl+Z.");
        } else {
            inspectorNeedsRefresh_ = true;
        }
    }

    void onInspectorSectionToggle(MyGUI::Widget* header) {
        if (ignoreInspectorChange_ || !header) {
            return;
        }
        const auto* section = header->getUserData<int>(false);
        if (!section || *section < 0 || *section >= static_cast<int>(InspectorSection::Count)) {
            return;
        }
        auto& expanded = inspectorSectionExpanded_[static_cast<std::size_t>(*section)];
        expanded = !expanded;
        inspectorNeedsRefresh_ = true;
        inspectorSectionRefreshPending_ = true;
    }

    void onInspectorComboChange(MyGUI::ComboBox* combo, std::size_t index) {
        if (ignoreInspectorChange_ || !combo || index >= combo->getItemCount()) {
            return;
        }
        const auto* binding = combo->getUserData<InspectorBinding>(false);
        if (!binding || binding->entity != selected_ || !world_.alive(binding->entity)) {
            return;
        }
        history_->commit(world_, selected_);
        bool changed = false;
        switch (binding->field) {
        case InspectorField::Tag:
            if (const auto* value = combo->getItemDataAt<std::string>(index, false)) {
                world_.add(selected_, ObjectTag{*value});
                changed = true;
            }
            break;
        case InspectorField::Layer:
            if (const auto* value = combo->getItemDataAt<int>(index, false)) {
                world_.add(selected_, ObjectLayer{*value});
                changed = true;
            }
            break;
        case InspectorField::ColliderShape:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                if (const auto* value = combo->getItemDataAt<int>(index, false);
                    value && *value >= 0 && *value <= int(ColliderShape::Mesh)) {
                    collider->shape = static_cast<ColliderShape>(*value);
                    changed = true;
                }
            }
            break;
        default:
            break;
        }
        if (changed) {
            history_->commit(world_, selected_);
            updateHierarchy(world_);
            hierarchyDirty_ = true;
            inspectorNeedsRefresh_ = true;
            setStatus("Updated object properties.");
        }
    }

    void onInspectorToggle(MyGUI::Widget* widget) {
        if (ignoreInspectorChange_ || !widget) {
            return;
        }
        const auto* binding = widget->getUserData<InspectorBinding>(false);
        if (!binding || binding->entity != selected_ || !world_.alive(binding->entity)) {
            return;
        }
        history_->commit(world_, selected_);
        bool changed = true;
        switch (binding->field) {
        case InspectorField::ObjectEnabled: {
            const auto* activity = world_.tryGet<ObjectActivity>(selected_);
            setObjectActive(world_, selected_, !activity || !activity->enabled);
            break;
        }
        case InspectorField::StaticToggle:
            world_.get<Transform>(selected_).isStatic = !world_.get<Transform>(selected_).isStatic;
            break;
        case InspectorField::MeshCastShadow:
            if (auto* mesh = world_.tryGet<MeshRenderer>(selected_)) {
                mesh->castShadow = !mesh->castShadow;
            } else {
                changed = false;
            }
            break;
        case InspectorField::MeshCheckerboard:
            if (auto* mesh = world_.tryGet<MeshRenderer>(selected_)) {
                mesh->checkerboard = !mesh->checkerboard;
            } else {
                changed = false;
            }
            break;
        case InspectorField::ColliderTrigger:
            if (auto* collider = world_.tryGet<Collider>(selected_)) {
                collider->isTrigger = !collider->isTrigger;
            } else {
                changed = false;
            }
            break;
        case InspectorField::RigidbodyGravity:
            if (auto* body = world_.tryGet<RigidBody>(selected_)) {
                body->useGravity = !body->useGravity;
            } else {
                changed = false;
            }
            break;
        case InspectorField::RigidbodyKinematic:
            if (auto* body = world_.tryGet<RigidBody>(selected_)) {
                body->isKinematic = !body->isKinematic;
            } else {
                changed = false;
            }
            break;
        case InspectorField::CameraActive:
            if (auto* camera = world_.tryGet<Camera>(selected_)) {
                const bool enabled = !camera->active;
                if (enabled) {
                    activateCamera(world_, selected_);
                } else {
                    camera->active = false;
                }
            } else {
                changed = false;
            }
            break;
        case InspectorField::CameraOrthographic:
            if (auto* camera = world_.tryGet<Camera>(selected_)) {
                camera->orthographic = !camera->orthographic;
            } else {
                changed = false;
            }
            break;
        case InspectorField::LightEnabled:
        case InspectorField::LightShadows: {
            LightSettings* light = world_.tryGet<DirectionalLight>(selected_);
            if (!light) {
                light = world_.tryGet<PointLight>(selected_);
            }
            if (!light) {
                light = world_.tryGet<SpotLight>(selected_);
            }
            if (!light) {
                changed = false;
            } else if (binding->field == InspectorField::LightEnabled) {
                light->enabled = !light->enabled;
            } else {
                light->shadows = !light->shadows;
            }
            break;
        }
        case InspectorField::AudioLooping:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->looping = !source->looping;
            } else {
                changed = false;
            }
            break;
        case InspectorField::AudioMuted:
            if (auto* source = world_.tryGet<AudioSource>(selected_)) {
                source->muted = !source->muted;
            } else {
                changed = false;
            }
            break;
        default:
            changed = false;
            break;
        }
        if (changed) {
            history_->commit(world_, selected_);
            inspectorNeedsRefresh_ = true;
            setStatus("Updated component setting. Undo is available with Ctrl+Z.");
        }
    }

    bool projectDirty() const {
        return currentProject_.empty() ||
               projectContentState(const_cast<World&>(world_), reservedSource_, camera_) !=
                   savedProjectState_;
    }

    void updateWindowTitle() {
        const std::string level =
            levels_ && !levels_->current().empty() ? levels_->current() : "Untitled";
        const auto title = projectWindowTitle(currentProject_, dirty_, level);
        SDL_SetWindowTitle(window_, (title + " - MyGUI").c_str());
    }

    void setStatus(std::string message) {
        if (status_ != message && !message.empty()) {
            consoleLines_.push_back(message);
            if (consoleLines_.size() > 1000) {
                consoleLines_.erase(consoleLines_.begin());
            }
        }
        status_ = std::move(message);
        updateStatus();
        refreshConsole();
    }

    void updateStatus() {
        if (launcherStatus_) {
            launcherStatus_->setCaption(status_.empty() ? "Choose a project to begin."
                                                        : MyGUI::UString(status_));
        }
        if (footerStatus_) {
            footerStatus_->setCaption(status_.empty() ? "Ready" : MyGUI::UString(status_));
        }
    }

    void showEditor(bool show) {
        editorMode_ = show;
        launcherScreen_->setVisible(!show);
        editorScreen_->setVisible(show);
        if (show) {
            refreshRecentList();
            refreshHierarchy();
            refreshInspector(true);
            refreshLevelList();
            updateWindowTitle();
        }
    }

    void onNewProject(MyGUI::Widget*) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before creating another project.");
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus(
                "Wait for the Game Export file operation to finish before creating a project.");
            return;
        }
        if (projectDialog_.pending()) {
            setStatus("Finish the current file dialog first.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (editorMode_ && projectDirty()) {
            const int decision = askUnsaved("Save changes before creating another project?");
            if (decision == 0 || (decision == 1 && !saveProject())) {
                return;
            }
        }
        if (gameExportPanel_->getVisible()) {
            closeGameExport(nullptr);
        }
        setStatus("Choose a name and location for the new project.");
        projectDialog_.show(window_, true, {});
    }

    void onOpenProject(MyGUI::Widget*) {
        requestOpenProject();
    }

    void requestOpenProject() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before switching projects.");
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus(
                "Wait for the Game Export file operation to finish before switching projects.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (editorMode_ && projectDirty()) {
            const int decision = askUnsaved("Open another project?");
            if (decision == 0) {
                return;
            }
            if (decision == 1 && !saveProject()) {
                return;
            }
        }
        if (gameExportPanel_->getVisible()) {
            closeGameExport(nullptr);
        }
        projectDialog_.show(window_, false, currentProject_);
        setStatus("Waiting for the system project picker.");
    }

    void onOpenRecent(MyGUI::Widget*) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before switching projects.");
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus(
                "Wait for the Game Export file operation to finish before switching projects.");
            return;
        }
        if (recentSelection_ >= recent_.paths().size()) {
            setStatus("Select a recent project first.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (editorMode_ && projectDirty()) {
            const int decision = askUnsaved("Open the selected recent project?");
            if (decision == 0) {
                return;
            }
            if (decision == 1 && !saveProject()) {
                return;
            }
        }
        if (gameExportPanel_->getVisible()) {
            closeGameExport(nullptr);
        }
        projectDialog_.openRecent(recent_.paths()[recentSelection_]);
    }

    void onRecentSelection(MyGUI::ListBox*, std::size_t index) {
        if (!ignoreRecentChange_) {
            recentSelection_ = index;
        }
    }

    void pollProjectDialog() {
        auto result = projectDialog_.poll();
        if (!result) {
            return;
        }
        if (importPending_) {
            importPending_ = false;
            if (!result->error.empty()) {
                setStatus(result->error);
                return;
            }
            std::vector<std::string> paths = result->paths;
            if (paths.empty() && !result->path.empty()) {
                paths.push_back(result->path);
            }
            if (paths.empty()) {
                setStatus("Asset import cancelled.");
                return;
            }
            std::vector<std::string> imported;
            std::vector<std::string> errors;
            for (const auto& path : paths) {
                try {
                    imported.push_back(assets_.import(path, currentFolder_));
                } catch (const std::exception& error) {
                    errors.push_back(std::filesystem::path(path).filename().string() + ": " +
                                     error.what());
                }
            }
            refreshAssetList();
            refreshScriptList();
            if (!imported.empty()) {
                selectedAsset_ = imported.front();
            }
            if (errors.empty()) {
                setStatus("Imported " + std::to_string(imported.size()) + " asset(s).");
            } else {
                std::string summary = "Some assets could not be imported: ";
                for (std::size_t i = 0; i < std::min<std::size_t>(errors.size(), 3); ++i) {
                    if (i) {
                        summary += "; ";
                    }
                    summary += errors[i];
                }
                setStatus(std::move(summary));
            }
            return;
        }
        const bool saveAs = std::exchange(saveAsPending_, false);
        if (!result->error.empty()) {
            setStatus(result->error);
            return;
        }
        if (result->path.empty()) {
            return;
        }
        std::string path = result->path;
        try {
            if (result->saving && saveAs) {
                if (saveProjectAs(path)) {
                    setStatus("Saved project as " + std::filesystem::path(path).stem().string());
                }
                return;
            }
            if (result->saving) {
                const auto created =
                    ProjectCreation::create(path, [&](const std::filesystem::path& project) {
                        std::string error;
                        if (!ProjectIO::save(
                                project.string(), world_, "", camera_, meshes_, error)) {
                            throw std::runtime_error(
                                error.empty() ? "Could not save the new project" : error);
                        }
                    });
                path = created.string();
            }
            std::string error;
            if (!openProject(path, error)) {
                setStatus(error.empty() ? "Could not open the project." : error);
                return;
            }
            recent_.remember(path);
            refreshRecentList();
            setStatus("Opened " + std::filesystem::path(path).stem().string());
            showEditor(true);
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void configurePlayRuntime() {
        if (playRuntime_.active() || currentProject_.empty() || assets_.root.empty()) {
            return;
        }
        playRuntime_.configure(
            world_, assets_.root, meshes_, std::filesystem::u8path(currentProject_).parent_path());
        auto& input = playRuntime_.input();
        input.window = window_;
        input.enabled = false;
        input.mouseEnabled = false;
        playRuntime_.setLogger([this](const std::string& text) {
            SDL_Log("LuauScript: %s", text.c_str());
            setStatus(text);
        });
        playRuntime_.setMouseLock([this](bool locked) {
            auto& runtimeInput = playRuntime_.input();
            if (locked && !runtimeInput.enabled) {
                return false;
            }
            return runtimeInput.lockCursor(locked);
        });
        loadInputBindings();
    }

    bool openProject(const std::string& path, std::string& error) {
        if (playRuntime_.active()) {
            error = "Stop Play mode before switching projects.";
            return false;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            error = "Wait for the Game Export file operation to finish before switching projects.";
            return false;
        }
        try {
            AssetManager stagedAssets;
            stagedAssets.root = existingProjectAssetsPath(path);
            std::filesystem::create_directories(stagedAssets.root);

            auto stagedLevels = std::make_unique<LevelSystem>(meshes_);
            stagedLevels->setRoot(stagedAssets.root);
            if (!stagedLevels->error.empty()) {
                throw std::runtime_error(stagedLevels->error);
            }
            const auto sceneName = stagedLevels->current().empty() && !stagedLevels->names().empty()
                                       ? stagedLevels->names().front()
                                       : stagedLevels->current();

            World stagedWorld;
            OrbitCamera stagedCamera;
            std::string stagedSource;
            const auto scenePath = sceneName.empty()
                                       ? std::filesystem::path(path)
                                       : stagedAssets.resolve(LevelSystem::path(sceneName));
            if (!ProjectIO::load(
                    scenePath.string(), stagedWorld, stagedSource, stagedCamera, meshes_, error)) {
                return false;
            }
            const auto originalState = projectContentState(stagedWorld, stagedSource, stagedCamera);
            ProjectIO::pruneMissingAssets(stagedWorld, stagedAssets);
            Terrains::update(stagedWorld, stagedAssets);
            ProjectIO::pruneMissingAssets(stagedWorld, stagedAssets);
            updateHierarchy(stagedWorld);

            world_.adopt(std::move(stagedWorld));
            assets_ = std::move(stagedAssets);
            clearScriptDocument();
            tagSettings_.load(assets_);
            layerSettings_.load(assets_);
            currentFolder_.clear();
            levels_ = std::move(stagedLevels);
            levels_->commit(sceneName, false);
            renderer_.setAssetRoot(assets_.root);
            camera_ = stagedCamera;
            reservedSource_ = std::move(stagedSource);
            currentProject_ = path;
            configurePlayRuntime();
            loadGameExportSettings();
            savedProjectState_ = originalState;
            dirty_ = savedProjectState_ != projectContentState(world_, reservedSource_, camera_);
            selected_ = {};
            hierarchyRootCollapsed_ = false;
            hierarchyCollapsedNodes_.clear();
            hierarchySelection.clear();
            hierarchyPrimary = {};
            history_ = std::make_unique<EditorHistory>(world_, selected_);
            hierarchyDirty_ = true;
            inspectorNeedsRefresh_ = true;
            refreshLevelList();
            refreshAssetList();
            refreshScriptList();
            updateWindowTitle();
            updatePlaybackControls();
            error.clear();
            return true;
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        }
    }

    bool saveProject() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before saving editor changes.");
            return false;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus("Wait for the Game Export file operation to finish before saving.");
            return false;
        }
        if (currentProject_.empty() || !levels_) {
            setStatus("Create or open a project before saving.");
            return false;
        }
        try {
            if (levels_->busy()) {
                throw std::runtime_error("Wait for the level transition to finish before saving.");
            }
            levels_->saveCurrent(world_, reservedSource_, camera_);
            const auto targetAssets = projectAssetsPath(currentProject_);
            assets_.copyTo(targetAssets);
            AssetManager destination;
            destination.root = targetAssets;
            Terrains::saveAll(world_, destination);
            tagSettings_.save(destination);
            layerSettings_.save(destination);
            if (!tagSettings_.error.empty() || !layerSettings_.error.empty()) {
                throw std::runtime_error(!tagSettings_.error.empty() ? tagSettings_.error
                                                                     : layerSettings_.error);
            }
            std::string error;
            if (!ProjectIO::save(
                    currentProject_, world_, reservedSource_, camera_, meshes_, error)) {
                throw std::runtime_error(error.empty() ? "Could not save the project." : error);
            }
            if (std::filesystem::weakly_canonical(assets_.root) !=
                std::filesystem::weakly_canonical(targetAssets)) {
                assets_.root = targetAssets;
                levels_->setRoot(targetAssets);
                renderer_.setAssetRoot(targetAssets);
            }
            savedProjectState_ = projectContentState(world_, reservedSource_, camera_);
            dirty_ = false;
            recent_.remember(currentProject_);
            refreshRecentList();
            updateWindowTitle();
            setStatus("Project and current level saved.");
            return true;
        } catch (const std::exception& error) {
            setStatus(error.what());
            return false;
        }
    }

    bool saveProjectAs(const std::string& destinationPath) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before saving the project as another file.");
            return false;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus("Wait for the Game Export file operation to finish before saving as.");
            return false;
        }
        if (destinationPath.empty() || !levels_) {
            setStatus("Choose a valid destination after opening a project.");
            return false;
        }
        if (std::filesystem::absolute(destinationPath).lexically_normal() ==
            std::filesystem::absolute(currentProject_).lexically_normal()) {
            return saveProject();
        }
        try {
            if (levels_->busy()) {
                throw std::runtime_error("Wait for the level transition to finish before saving.");
            }
            const auto path = std::filesystem::absolute(destinationPath).lexically_normal();
            std::filesystem::create_directories(path.parent_path());
            levels_->saveCurrent(world_, reservedSource_, camera_);
            const auto targetAssets = projectAssetsPath(path);
            assets_.copyTo(targetAssets);
            AssetManager destination;
            destination.root = targetAssets;
            const auto sourceInputSettings = InputBindings::path(assets_);
            const auto destinationInputSettings = InputBindings::path(destination);
            if (std::filesystem::exists(sourceInputSettings) &&
                std::filesystem::absolute(sourceInputSettings).lexically_normal() !=
                    std::filesystem::absolute(destinationInputSettings).lexically_normal()) {
                std::filesystem::create_directories(destinationInputSettings.parent_path());
                std::filesystem::copy_file(sourceInputSettings,
                                           destinationInputSettings,
                                           std::filesystem::copy_options::overwrite_existing);
            }
            const auto sourceExportSettings = gameExportSettingsPath(assets_.root);
            const auto destinationExportSettings = gameExportSettingsPath(targetAssets);
            if (std::filesystem::exists(sourceExportSettings) &&
                std::filesystem::absolute(sourceExportSettings).lexically_normal() !=
                    std::filesystem::absolute(destinationExportSettings).lexically_normal()) {
                std::filesystem::create_directories(destinationExportSettings.parent_path());
                std::filesystem::copy_file(sourceExportSettings,
                                           destinationExportSettings,
                                           std::filesystem::copy_options::overwrite_existing);
            }
            Terrains::saveAll(world_, destination);
            tagSettings_.save(destination);
            layerSettings_.save(destination);
            if (!tagSettings_.error.empty() || !layerSettings_.error.empty()) {
                throw std::runtime_error(!tagSettings_.error.empty() ? tagSettings_.error
                                                                     : layerSettings_.error);
            }
            std::string error;
            if (!ProjectIO::save(path.string(), world_, reservedSource_, camera_, meshes_, error)) {
                throw std::runtime_error(error.empty() ? "Could not save the project." : error);
            }
            assets_.root = targetAssets;
            levels_->setRoot(targetAssets);
            renderer_.setAssetRoot(targetAssets);
            currentProject_ = path.string();
            configurePlayRuntime();
            loadGameExportSettings();
            savedProjectState_ = projectContentState(world_, reservedSource_, camera_);
            dirty_ = false;
            recent_.remember(currentProject_);
            refreshRecentList();
            refreshAssetList();
            refreshScriptList();
            updateWindowTitle();
            return true;
        } catch (const std::exception& error) {
            setStatus(error.what());
            return false;
        }
    }

    void onBackupProject() {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before backing up editor changes.");
            return;
        }
        if (currentProject_.empty()) {
            setStatus("Open a project before creating a backup.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (projectDirty() && !saveProject()) {
            return;
        }
        try {
            const auto backup = backupProject(currentProject_);
            setStatus("Project backup created: " + backup.string());
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void updatePlaybackControls() {
        const bool active = playRuntime_.active();
        if (playButton_) {
            playButton_->setEnabled(editorMode_ && !active && levels_ && !currentProject_.empty());
        }
        if (pauseButton_) {
            pauseButton_->setCaption(playRuntime_.playing() ? "||" : ">");
            pauseButton_->setEnabled(active);
        }
        if (stopButton_) {
            stopButton_->setEnabled(active);
        }
    }

    void setRuntimeEditingEnabled(bool enabled) {
        if (menuBar_) {
            menuBar_->setEnabled(enabled);
        }
        const std::array<MyGUI::Widget*, 23> runtimeControls{
            levelDialogOverlay_,   levelDialogPanel_,
            hierarchyContextMenu_, projectSettingsPanel_,
            inputSettingsPanel_,   editorSettingsPanel_,
            gameExportPanel_,      scriptNewButton_,
            scriptSaveButton_,     scriptCheckButton_,
            scriptAttachButton_,   scriptFind_,
            scriptFindButton_,     scriptList_,
            scriptSource_,         assetList_,
            assetRefreshButton_,   assetFolderButton_,
            assetImportButton_,    consoleClearButton_,
            transformPivotLabel_,  transformPivotCombo_,
            transformToolCombo_};
        for (MyGUI::Widget* control : runtimeControls) {
            if (control) {
                control->setEnabled(enabled);
            }
        }
        if (!enabled && levelDialogOverlay_) {
            closeLevelDialog();
        }
        if (!enabled && hierarchyContextMenu_) {
            hierarchyContextMenu_->setVisible(false);
        }
        hierarchyPanel_->setEnabled(enabled);
        inspectorPanel_->setEnabled(enabled);
        scenePanel_->setEnabled(enabled);
        if (scriptTab_) {
            scriptTab_->setEnabled(enabled);
        }
        if (assetsTab_) {
            assetsTab_->setEnabled(enabled);
        }
        if (inputSettingsPanel_) {
            inputSettingsPanel_->setVisible(false);
        }
        if (projectSettingsPanel_) {
            projectSettingsPanel_->setVisible(false);
        }
        if (editorSettingsPanel_) {
            editorSettingsPanel_->setVisible(false);
        }
    }

    void onPlay(MyGUI::Widget*) {
        if (!editorMode_ || playRuntime_.active()) {
            return;
        }
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus("Wait for Game Export to finish before entering Play mode.");
            return;
        }
        if (currentProject_.empty() || !levels_) {
            setStatus("Open a project before entering Play mode.");
            return;
        }
        if (projectDialog_.pending() || levels_->busy()) {
            setStatus("Finish the current project or level operation before Play.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (projectDirty() && !saveProject()) {
            return;
        }
        closeGameExport(nullptr);
        finishTransformDrag();
        sceneClick_ = sceneOrbit_ = scenePan_ = sceneOrientation_ = false;
        try {
            levels_->saveCurrent(world_, reservedSource_, camera_);
            refreshLevelList();
            configurePlayRuntime();
            playEditSelection_ = selected_;
            if (!playRuntime_.start(world_)) {
                const auto& error = playRuntime_.error();
                throw std::runtime_error(error.empty() ? "Could not start Play mode." : error);
            }
            reportedRuntimeError_.clear();
            panelVisible_[6] = true;
            if (windowsMenuItems_[6]) {
                windowsMenuItems_[6]->setItemChecked(true);
            }
            centerTabs_->setIndexSelected(1);
            relayout();
            setRuntimeEditingEnabled(false);
            updatePlaybackControls();
            setStatus("Play mode started. F5 Play, F6 Pause/Resume, F7 Stop.");
        } catch (const std::exception& error) {
            if (playRuntime_.active()) {
                playRuntime_.stop(world_);
            }
            if (levels_) {
                LevelSystem::active = levels_.get();
            }
            setRuntimeEditingEnabled(true);
            updatePlaybackControls();
            setStatus(std::string("Play mode failed: ") + error.what());
        }
    }

    void onPause(MyGUI::Widget*) {
        if (!playRuntime_.active()) {
            return;
        }
        playRuntime_.pause();
        updatePlaybackControls();
        setStatus(playRuntime_.playing() ? "Play mode resumed." : "Play mode paused.");
    }

    void onStopPlay(MyGUI::Widget*) {
        if (!playRuntime_.active()) {
            return;
        }
        playRuntime_.stop(world_);
        selected_ = world_.alive(playEditSelection_) ? playEditSelection_ : Entity{};
        if (levels_) {
            LevelSystem::active = levels_.get();
        }
        sceneClick_ = sceneOrbit_ = scenePan_ = sceneOrientation_ = false;
        reportedRuntimeError_.clear();
        updateHierarchy(world_);
        syncHierarchySelection(world_, selected_);
        hierarchyDirty_ = true;
        inspectorNeedsRefresh_ = true;
        refreshHierarchy();
        refreshInspector(true);
        refreshLevelList();
        setRuntimeEditingEnabled(true);
        updatePlaybackControls();
        dirty_ = projectDirty();
        updateWindowTitle();
        setStatus("Play mode stopped; the editor snapshot was restored.");
    }

    void pollRuntimeLevelTransition() {
        if (!playRuntime_.active()) {
            return;
        }
        if (auto transition = playRuntime_.pollLevel()) {
            world_.adopt(std::move(transition->level->world));
            selected_ = {};
            hierarchySelection.clear();
            hierarchyPrimary = {};
            updateHierarchy(world_);
            playRuntime_.enterLevel(world_, *transition);
            hierarchyDirty_ = true;
            inspectorNeedsRefresh_ = true;
            setStatus("Loaded runtime level " + transition->name + ".");
        }
        if (auto failure = playRuntime_.takeLevelFailure()) {
            setStatus("Runtime level '" + failure->name + "' failed: " + failure->error);
        }
    }

    void onSaveProject(MyGUI::Widget*) {
        saveProject();
    }

    void onSaveLevel(MyGUI::Widget*) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before saving the editor level.");
            return;
        }
        if (!levels_) {
            setStatus("Open a project before saving a level.");
            return;
        }
        try {
            if (levels_->busy()) {
                throw std::runtime_error("Wait for the level transition to finish before saving.");
            }
            levels_->saveCurrent(world_, reservedSource_, camera_);
            refreshLevelList();
            setStatus("Saved level " + levels_->current());
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    int askUnsaved(const char* action) {
        SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Save"},
            {0, 2, "Discard"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
        };
        SDL_MessageBoxData message{};
        message.flags = SDL_MESSAGEBOX_WARNING;
        message.window = window_;
        message.title = "Unsaved project changes";
        message.message = action;
        message.numbuttons = int(std::size(buttons));
        message.buttons = buttons;
        message.colorScheme = nullptr;
        int button = 0;
        if (!SDL_ShowMessageBox(&message, &button)) {
            return 0;
        }
        return button == 1 ? 1 : button == 2 ? 2 : 0;
    }

    bool requestQuit() {
        if (exportJob_.valid() || exportPicker_.pending()) {
            setStatus("Wait for the Game Export file operation to finish before quitting.");
            return false;
        }
        if (playRuntime_.active()) {
            onStopPlay(nullptr);
        }
        if (scriptDirty_ && !resolveScriptBeforeSwitch()) {
            return false;
        }
        if (!editorMode_ || !projectDirty()) {
            return true;
        }
        const int decision = askUnsaved("Save your changes before closing LegacyEngine?");
        if (decision == 0) {
            return false;
        }
        if (decision == 2) {
            return true;
        }
        return saveProject();
    }

    void onExit(MyGUI::Widget*) {
        if (requestQuit()) {
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        }
    }

    void handleShortcut(const SDL_KeyboardEvent& key) {
        if (key.repeat || !editorMode_) {
            return;
        }
        auto& input = MyGUI::InputManager::getInstance();
        const bool control = (key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0;
        auto* keyFocus = input.getKeyFocusWidget();
        if (levelDialogOverlay_ && levelDialogOverlay_->getVisible()) {
            if (key.scancode == SDL_SCANCODE_ESCAPE) {
                onLevelDialogCancel(nullptr);
            }
            return;
        }
        if (!input.isFocusKey()) {
            if (key.scancode == SDL_SCANCODE_F5) {
                onPlay(nullptr);
                return;
            }
            if (key.scancode == SDL_SCANCODE_F6 && playRuntime_.active()) {
                onPause(nullptr);
                return;
            }
            if (key.scancode == SDL_SCANCODE_F7 && playRuntime_.active()) {
                onStopPlay(nullptr);
                return;
            }
        }
        if (playRuntime_.active() || exportJob_.valid() || exportPicker_.pending()) {
            return;
        }
        if (key.scancode == SDL_SCANCODE_F2 && world_.alive(selected_) &&
            (keyFocus == hierarchyList_ || keyFocus == inspectorNameEdit_ || !input.isFocusKey())) {
            beginRenameSelected();
            return;
        }
        if (control && key.scancode == SDL_SCANCODE_S && shift) {
            onSaveAs();
            return;
        }
        if (control && key.scancode == SDL_SCANCODE_S && keyFocus == scriptSource_) {
            saveCurrentScript();
            return;
        }
        if (control && key.scancode == SDL_SCANCODE_F && bottomTabs_ &&
            bottomTabs_->getIndexSelected() == 2 &&
            (keyFocus == scriptSource_ || keyFocus == scriptFind_)) {
            if (keyFocus == scriptFind_) {
                onFindScriptText(nullptr);
            } else {
                input.setKeyFocusWidget(scriptFind_);
            }
            return;
        }
        if (input.isFocusKey()) {
            return;
        }
        if (control && key.scancode == SDL_SCANCODE_S) {
            saveProject();
        } else if (control && key.scancode == SDL_SCANCODE_O) {
            requestOpenProject();
        } else if (control && key.scancode == SDL_SCANCODE_Z && shift) {
            onRedo(nullptr);
        } else if (control && key.scancode == SDL_SCANCODE_Z) {
            onUndo(nullptr);
        } else if (control && key.scancode == SDL_SCANCODE_Y) {
            onRedo(nullptr);
        } else if (control && key.scancode == SDL_SCANCODE_D) {
            duplicateSelected();
        } else if (control && key.scancode == SDL_SCANCODE_C) {
            copySelected();
        } else if (control && key.scancode == SDL_SCANCODE_V) {
            pasteSelected();
        } else if (!control && key.scancode == SDL_SCANCODE_F) {
            onFrameAll(nullptr);
        } else if (key.scancode == SDL_SCANCODE_DELETE && world_.alive(selected_)) {
            deleteSelected();
        }
    }

    void onAddCube(MyGUI::Widget*) {
        if (!editorMode_) {
            setStatus("Switch to the editor before adding scene objects.");
            return;
        }
        createObject(3);
    }

    void onDeleteSelected(MyGUI::Widget*) {
        deleteSelected();
    }

    void deleteSelected() {
        if (!world_.alive(selected_)) {
            return;
        }
        history_->commit(world_, selected_);
        destroyHierarchy(world_, selected_);
        selected_ = {};
        hierarchySelection.clear();
        hierarchyPrimary = {};
        history_->commit(world_, selected_);
        hierarchyDirty_ = true;
        refreshHierarchy();
        refreshInspector(true);
        setStatus("Deleted the selected object. Undo is available with Ctrl+Z.");
    }

    void onFrameAll(MyGUI::Widget*) {
        const auto entities = world_.entities();
        bool found = false;
        Vec3 low{}, high{};
        for (const auto entity : entities) {
            const auto* transform = world_.tryGet<Transform>(entity);
            if (!transform || !world_.has<MeshRenderer>(entity)) {
                continue;
            }
            const Vec3 position = transform->position;
            const float radius = std::max({std::abs(transform->scale.x),
                                           std::abs(transform->scale.y),
                                           std::abs(transform->scale.z),
                                           .5f});
            if (!found) {
                low = position - Vec3{radius, radius, radius};
                high = position + Vec3{radius, radius, radius};
                found = true;
            } else {
                low = {std::min(low.x, position.x - radius),
                       std::min(low.y, position.y - radius),
                       std::min(low.z, position.z - radius)};
                high = {std::max(high.x, position.x + radius),
                        std::max(high.y, position.y + radius),
                        std::max(high.z, position.z + radius)};
            }
        }
        if (found) {
            const Vec3 centre = (low + high) * .5f;
            const Vec3 extent = high - low;
            camera_.focus(centre,
                          std::max({extent.x, extent.y, extent.z}) * .5f,
                          sceneRect_.width / std::max(sceneRect_.height, 1.0f));
            setStatus("Framed scene objects.");
        }
    }

    void openLevelDialog(bool rename) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before creating, renaming, or loading an editor level.");
            return;
        }
        if (!levels_ || !editorMode_) {
            setStatus("Open a project before managing levels.");
            return;
        }
        if (levels_->busy()) {
            setStatus("Wait for the current level transition to finish.");
            return;
        }
        if (rename && levels_->current().empty()) {
            setStatus("Load a level before renaming it.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        levelDialogRename_ = rename;
        levelDialogTitle_->setCaption(rename ? "RENAME LEVEL" : "NEW LEVEL");
        levelDialogHint_->setCaption(rename ? "Current level is saved first."
                                            : "Creates an empty level.");
        levelDialogSubmitButton_->setCaption(rename ? "Rename" : "Create");
        levelNameEdit_->setCaption(rename ? levels_->current() : "New Level");
        if (hierarchyContextMenu_) {
            hierarchyContextMenu_->setVisible(false);
        }
        levelDialogPanel_->setVisible(true);
        levelDialogOverlay_->setVisible(true);
        auto& input = MyGUI::InputManager::getInstance();
        input.setKeyFocusWidget(levelNameEdit_);
        levelNameEdit_->setTextSelection(0, levelNameEdit_->getTextLength());
    }

    void onCreateLevel(MyGUI::Widget*) {
        openLevelDialog(false);
    }

    void onLevelDialogNameAccept(MyGUI::EditBox*) {
        onLevelDialogSubmit(nullptr);
    }

    void setLevelDialogError(const std::string& message) {
        levelDialogHint_->setCaption(message);
        setStatus(message);
    }

    void closeLevelDialog() {
        levelDialogOverlay_->setVisible(false);
        levelDialogRename_ = false;
        MyGUI::InputManager::getInstance().resetKeyFocusWidget(levelNameEdit_);
    }

    void onLevelDialogCancel(MyGUI::Widget*) {
        closeLevelDialog();
    }

    void onLevelDialogSubmit(MyGUI::Widget*) {
        if (!levels_ || !editorMode_ || playRuntime_.active()) {
            setLevelDialogError("Level changes are not available right now.");
            return;
        }
        if (levels_->busy()) {
            setLevelDialogError("Wait for the current level transition to finish.");
            return;
        }
        const std::string name = levelNameEdit_->getCaption().asUTF8();
        if (!LevelSystem::validName(name)) {
            setLevelDialogError("Use a level name without path separators or reserved characters.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            levelDialogHint_->setCaption(status_);
            return;
        }
        if (levelDialogRename_) {
            try {
                levels_->saveCurrent(world_, reservedSource_, camera_);
                levels_->renameCurrent(name);
                refreshLevelList();
                refreshHierarchy();
                dirty_ = projectDirty();
                updateWindowTitle();
                closeLevelDialog();
                setStatus("Renamed current level to " + levels_->current() + ".");
            } catch (const std::exception& error) {
                setLevelDialogError(error.what());
            }
            return;
        }

        if (projectDirty()) {
            const int decision = askUnsaved("Save the current project before creating a level?");
            if (decision == 0) {
                return;
            }
            if (decision == 1 && !saveProject()) {
                levelDialogHint_->setCaption(status_);
                return;
            }
        }
        try {
            levels_->create(name);
            refreshLevelList();
            if (!levels_->load(name)) {
                throw std::runtime_error(levels_->error.empty() ? "Could not load the new level."
                                                                : levels_->error);
            }
            closeLevelDialog();
            setStatus("Loading level " + name + "...");
        } catch (const std::exception& error) {
            setLevelDialogError(error.what());
        }
    }

    void openLevel(const std::string& name) {
        if (playRuntime_.active()) {
            setStatus("Stop Play mode before loading another editor level.");
            return;
        }
        if (!levels_ || !editorMode_ ||
            std::find(levels_->names().begin(), levels_->names().end(), name) ==
                levels_->names().end()) {
            setStatus("That level is not available in the current project.");
            return;
        }
        if (name == levels_->current()) {
            return;
        }
        if (levels_->busy()) {
            setStatus("A level transition is already in progress.");
            return;
        }
        if (!resolveScriptBeforeSwitch()) {
            return;
        }
        if (projectDirty()) {
            const int decision = askUnsaved("Save the current project before switching levels?");
            if (decision == 0 || (decision == 1 && !saveProject())) {
                return;
            }
        }
        if (!levels_->load(name)) {
            setStatus(levels_->error);
            return;
        }
        setStatus("Loading level " + name + "...");
    }

    void refreshLevelList() {
        if (!levelsMenu_) {
            return;
        }
        levelsMenu_->removeAllItems();
        if (!levels_ || levels_->names().empty()) {
            auto* empty = menuAction(levelsMenu_, "No levels available", "project.noLevels");
            empty->setEnabled(false);
            return;
        }
        for (const auto& name : levels_->names()) {
            auto* item = menuAction(levelsMenu_, name.c_str(), "project.openLevel", name);
            item->setItemChecked(name == levels_->current());
        }
    }

    void pollLevelTransition() {
        if (!levels_) {
            return;
        }
        if (auto transition = levels_->poll()) {
            world_.adopt(std::move(transition->level->world));
            camera_ = transition->level->camera;
            reservedSource_ = std::move(transition->level->source);
            selected_ = {};
            hierarchyRootCollapsed_ = false;
            hierarchyCollapsedNodes_.clear();
            hierarchySelection.clear();
            hierarchyPrimary = {};
            updateHierarchy(world_);
            history_ = std::make_unique<EditorHistory>(world_, selected_);
            try {
                levels_->commit(transition->name, true);
                setStatus("Opened level " + transition->name + ".");
            } catch (const std::exception& error) {
                setStatus(error.what());
            }
            hierarchyDirty_ = true;
            refreshHierarchy();
            refreshInspector(true);
            refreshLevelList();
            dirty_ = projectDirty();
            updateWindowTitle();
        }
        if (auto failure = levels_->takeFailure()) {
            setStatus(failure->error);
        }
    }

    std::size_t hierarchyRowAt(float x, float y) {
        if (!hierarchyList_) {
            return MyGUI::ITEM_NONE;
        }
        for (std::size_t index = 0; index < hierarchyRows_.size(); ++index) {
            auto* row = hierarchyList_->getWidgetByIndex(index);
            if (row && x >= row->getAbsoluteLeft() && y >= row->getAbsoluteTop() &&
                x < row->getAbsoluteLeft() + row->getWidth() &&
                y < row->getAbsoluteTop() + row->getHeight()) {
                return index;
            }
        }
        return MyGUI::ITEM_NONE;
    }

    bool hierarchyDisclosureHit(std::size_t index, float x) {
        if (index >= hierarchyDepths_.size() || index >= hierarchyHasChildren_.size() ||
            !hierarchyHasChildren_[index]) {
            return false;
        }
        auto* row = hierarchyList_->getWidgetByIndex(index);
        if (!row) {
            return false;
        }
        constexpr int indentWidth = 8;
        constexpr int disclosureWidth = 16;
        const int disclosureRight =
            disclosureWidth + static_cast<int>(hierarchyDepths_[index]) * indentWidth;
        return x - row->getAbsoluteLeft() < disclosureRight;
    }

    void addHierarchyContextCreateMenu(MyGUI::MenuControl* menu, bool child) {
        auto* createMenu = submenu(menu, child ? "Create Child" : "Create");
        addHierarchyCreateItems(createMenu);
    }

    void showHierarchyContextMenu(std::size_t index, float x, float y, bool empty = false) {
        if (!hierarchyContextMenu_ || !editorMode_ || playRuntime_.active()) {
            return;
        }
        hierarchyContextMenu_->setVisible(false);
        hierarchyContextMenu_->removeAllItems();
        hierarchyContextEntity_ = {};
        hierarchyContextIsRoot_ = false;
        hierarchyContextIsEmpty_ = empty;

        if (!empty) {
            if (index == MyGUI::ITEM_NONE || index >= hierarchyRows_.size()) {
                return;
            }
            hierarchyContextIsRoot_ = index == 0;
            hierarchyContextEntity_ = hierarchyRows_[index];
            selected_ = hierarchyContextEntity_;
            syncHierarchySelection(world_, selected_);
            ignoreHierarchyChange_ = true;
            hierarchyList_->setIndexSelected(index);
            ignoreHierarchyChange_ = false;
            refreshInspector(true);
        }

        if (hierarchyContextIsRoot_) {
            auto* rename =
                menuAction(hierarchyContextMenu_, "Rename Level...", "hierarchy.level.rename");
            rename->setEnabled(levels_ && !levels_->current().empty() && !levels_->busy());
            hierarchyContextMenu_->addItem("", MyGUI::MenuItemType::Separator);
            addHierarchyContextCreateMenu(hierarchyContextMenu_, false);
        } else if (hierarchyContextIsEmpty_) {
            addHierarchyContextCreateMenu(hierarchyContextMenu_, false);
        } else if (world_.alive(hierarchyContextEntity_)) {
            const auto* name = world_.tryGet<ObjectName>(hierarchyContextEntity_);
            auto* heading = hierarchyContextMenu_->addItem(
                name && !name->value.empty() ? name->value : "GameObject");
            heading->setFontName(kFontName);
            heading->setEnabled(false);
            hierarchyContextMenu_->addItem("", MyGUI::MenuItemType::Separator);
            if (world_.has<Vehicle>(hierarchyContextEntity_)) {
                menuAction(hierarchyContextMenu_, "Create wheel meshes", "hierarchy.wheels");
            }
            addHierarchyContextCreateMenu(hierarchyContextMenu_, true);
            hierarchyContextMenu_->addItem("", MyGUI::MenuItemType::Separator);
            menuAction(hierarchyContextMenu_, "Rename...", "hierarchy.rename");
            menuAction(hierarchyContextMenu_, "Duplicate", "hierarchy.duplicate");
            auto* unparent = menuAction(hierarchyContextMenu_, "Unparent", "hierarchy.unparent");
            unparent->setEnabled(getParent(world_, hierarchyContextEntity_) != Entity{});
            menuAction(hierarchyContextMenu_, "Delete", "hierarchy.delete");
        }

        int windowWidth = 1, windowHeight = 1;
        SDL_GetWindowSize(window_, &windowWidth, &windowHeight);
        const int menuWidth = std::max(140, hierarchyContextMenu_->getWidth());
        const int menuHeight = std::max(24, hierarchyContextMenu_->getHeight());
        const int left = std::clamp(static_cast<int>(x), 0, std::max(0, windowWidth - menuWidth));
        const int top = std::clamp(static_cast<int>(y), 0, std::max(0, windowHeight - menuHeight));
        hierarchyContextMenu_->setPosition(left, top);
        hierarchyContextMenu_->setVisible(true);
    }

    void selectHierarchyContextEntity() {
        if (!world_.alive(hierarchyContextEntity_)) {
            setStatus("The selected hierarchy object is no longer available.");
            return;
        }
        selected_ = hierarchyContextEntity_;
        syncHierarchySelection(world_, selected_);
        refreshInspector(true);
    }

    void beginRenameSelected() {
        if (!world_.alive(selected_)) {
            return;
        }
        if (!panelVisible_[1]) {
            panelVisible_[1] = true;
            if (windowsMenuItems_[1]) {
                windowsMenuItems_[1]->setItemChecked(true);
            }
            relayout();
        }
        if (!inspectorNameEdit_) {
            refreshInspector(true);
        }
        if (inspectorNameEdit_) {
            auto& input = MyGUI::InputManager::getInstance();
            input.setKeyFocusWidget(inspectorNameEdit_);
            inspectorNameEdit_->setTextSelection(0, inspectorNameEdit_->getTextLength());
            setStatus("Rename the object in the Inspector Name field and press Enter.");
        }
    }

    void unparentHierarchyContextEntity() {
        selectHierarchyContextEntity();
        if (!world_.alive(selected_)) {
            return;
        }
        const auto roots = hierarchyBatch(world_, selected_);
        const bool hasParent = std::any_of(roots.begin(), roots.end(), [this](Entity entity) {
            return getParent(world_, entity) != Entity{};
        });
        if (!hasParent) {
            setStatus("The selected object is already at the level root.");
            return;
        }
        for (const Entity entity : roots) {
            if (!canParent(world_, entity, {})) {
                setStatus("Could not move the selected object to the level root.");
                return;
            }
        }
        history_->commit(world_, selected_);
        for (const Entity entity : roots) {
            setParent(world_, entity, {});
        }
        hierarchyRootCollapsed_ = false;
        updateHierarchy(world_);
        history_->commit(world_, selected_);
        hierarchyDirty_ = true;
        refreshHierarchy();
        inspectorNeedsRefresh_ = true;
        setStatus("Moved the selected object to the level root.");
    }

    void dropHierarchyObject(float x, float y) {
        if (!world_.alive(hierarchyDragSource_)) {
            return;
        }
        const float listLeft = static_cast<float>(hierarchyList_->getAbsoluteLeft());
        const float listTop = static_cast<float>(hierarchyList_->getAbsoluteTop());
        const float listRight = listLeft + hierarchyList_->getWidth();
        const float listBottom = listTop + hierarchyList_->getHeight();
        if (x < listLeft || y < listTop || x >= listRight || y >= listBottom) {
            return;
        }
        const std::size_t row = hierarchyRowAt(x, y);
        const Entity parent = row == MyGUI::ITEM_NONE || row == 0 ? Entity{} : hierarchyRows_[row];
        const auto roots = hierarchyBatch(world_, hierarchyDragSource_);
        if (roots.empty()) {
            return;
        }
        for (const Entity child : roots) {
            if (!canParent(world_, child, parent)) {
                setStatus("That drop would create an invalid hierarchy.");
                return;
            }
        }
        if (std::all_of(roots.begin(), roots.end(), [this, parent](Entity child) {
                return getParent(world_, child) == parent;
            })) {
            return;
        }
        history_->commit(world_, hierarchyDragSource_);
        for (const Entity child : roots) {
            setParent(world_, child, parent);
        }
        if (parent == Entity{}) {
            hierarchyRootCollapsed_ = false;
        } else {
            hierarchyCollapsedNodes_.erase(std::remove(hierarchyCollapsedNodes_.begin(),
                                                       hierarchyCollapsedNodes_.end(),
                                                       parent),
                                           hierarchyCollapsedNodes_.end());
        }
        updateHierarchy(world_);
        selected_ = hierarchyDragSource_;
        syncHierarchySelection(world_, selected_);
        history_->commit(world_, selected_);
        hierarchyDirty_ = true;
        refreshHierarchy();
        refreshInspector(true);
        setStatus(parent == Entity{} ? "Moved object to the level root."
                                     : "Reparented object in the hierarchy.");
    }

    void onHierarchySelection(MyGUI::ListBox*, std::size_t index) {
        if (ignoreHierarchyChange_ || index >= hierarchyRows_.size()) {
            return;
        }
        finishTransformDrag();
        selected_ = hierarchyRows_[index];
        syncHierarchySelection(world_, selected_);
        refreshInspector(true);
    }

    void onHierarchyItemNotify(MyGUI::ListBox*, const MyGUI::IBNotifyItemData& info) {
        if (ignoreHierarchyChange_ || info.notify != MyGUI::IBNotifyItemData::MousePressed ||
            info.index >= hierarchyRows_.size()) {
            return;
        }
        if (info.id == MyGUI::MouseButton::Right) {
            showHierarchyContextMenu(info.index, info.x, info.y);
            return;
        }
        if (info.id != MyGUI::MouseButton::Left) {
            return;
        }
        if (hierarchyDisclosureHit(info.index, static_cast<float>(info.x))) {
            if (info.index == 0) {
                hierarchyRootCollapsed_ = !hierarchyRootCollapsed_;
            } else {
                const Entity entity = hierarchyRows_[info.index];
                const auto collapsed = std::find(
                    hierarchyCollapsedNodes_.begin(), hierarchyCollapsedNodes_.end(), entity);
                if (collapsed == hierarchyCollapsedNodes_.end()) {
                    hierarchyCollapsedNodes_.push_back(entity);
                } else {
                    hierarchyCollapsedNodes_.erase(collapsed);
                }
            }
            hierarchyDirty_ = true;
            hierarchyRefreshPending_ = true;
            return;
        }
        if (info.index > 0 && world_.alive(hierarchyRows_[info.index])) {
            hierarchyDragCandidate_ = true;
            hierarchyDragActive_ = false;
            hierarchyDragSource_ = hierarchyRows_[info.index];
            hierarchyDragX_ = static_cast<float>(info.x);
            hierarchyDragY_ = static_cast<float>(info.y);
        }
    }

    void onHierarchyItemActivate(MyGUI::ListBox*, std::size_t index) {
        if (index == 0 || index >= hierarchyRows_.size() || !world_.alive(hierarchyRows_[index])) {
            return;
        }
        finishTransformDrag();
        selected_ = hierarchyRows_[index];
        syncHierarchySelection(world_, selected_);
        refreshInspector(true);
        beginRenameSelected();
    }

    static Vec3 axisVector(int axis) {
        return axis == 0 ? Vec3{1, 0, 0} : axis == 1 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
    }

    static void appendLine(MeshData& lines, Vec3 from, Vec3 to) {
        lines.vertices.push_back({from, {}});
        lines.vertices.push_back({to, {}});
    }

    static Vec3 axisColour(int axis) {
        return axis == 0   ? Vec3{.93f, .34f, .30f}
               : axis == 1 ? Vec3{.47f, .82f, .35f}
                           : Vec3{.35f, .61f, .95f};
    }

    OrientationGizmo orientationGizmo() const {
        OrientationGizmo result;
        if (sceneRect_.width < 100 || sceneRect_.height < 100) {
            return result;
        }
        const float size = std::min(126.0f, std::min(sceneRect_.width, sceneRect_.height));
        result.rect = {sceneRect_.x + sceneRect_.width - size, sceneRect_.y, size, size};
        result.centerX = result.rect.x + size * .5f;
        result.centerY = result.rect.y + size * .45f;
        result.radius = size * .286f;
        const Vec3 right = camera_.right(), up = camera_.up();
        const Vec3 eye = normalize(camera_.position() - camera_.target);
        std::size_t i = 0;
        for (int axis = 0; axis < 3; ++axis) {
            for (int sign : {-1, 1}) {
                const Vec3 direction = axisVector(axis) * static_cast<float>(sign);
                result.endpoints[i++] = {axis,
                                         sign,
                                         dot(direction, eye),
                                         {result.centerX + dot(direction, right) * result.radius,
                                          result.centerY - dot(direction, up) * result.radius,
                                          true}};
            }
        }
        std::stable_sort(result.endpoints.begin(),
                         result.endpoints.end(),
                         [](const auto& a, const auto& b) { return a.depth < b.depth; });
        result.valid = true;
        return result;
    }

    bool orientationWidgetContains(float x, float y) const {
        const auto gizmo = orientationGizmo();
        return gizmo.valid && gizmo.rect.contains(x, y);
    }

    bool orientationCenterHit(float x, float y, const OrientationGizmo& gizmo) const {
        return std::abs(x - gizmo.centerX) <= 9 && std::abs(y - gizmo.centerY) <= 9;
    }

    int orientationAxisHit(float x, float y, const OrientationGizmo& gizmo) const {
        int hit = -1;
        float closest = 12.0f * 12.0f;
        for (std::size_t i = 0; i < gizmo.endpoints.size(); ++i) {
            const auto& endpoint = gizmo.endpoints[i];
            const float dx = x - endpoint.screen.x;
            const float dy = y - endpoint.screen.y;
            const float distance = dx * dx + dy * dy;
            if (distance <= closest) {
                closest = distance;
                hit = static_cast<int>(i);
            }
        }
        return hit;
    }

    void updateOrientationLabels(const OrientationGizmo& gizmo) {
        if (!scenePanel_ || !orientationModeLabel_) {
            return;
        }
        if (!gizmo.valid) {
            for (auto* label : orientationLabels_) {
                if (label) {
                    label->setVisible(false);
                }
            }
            orientationModeLabel_->setVisible(false);
            return;
        }
        const int parentX = scenePanel_->getAbsoluteLeft();
        const int parentY = scenePanel_->getAbsoluteTop();
        for (int axis = 0; axis < 3; ++axis) {
            auto* label = orientationLabels_[axis];
            if (!label) {
                continue;
            }
            const auto endpoint = std::find_if(
                gizmo.endpoints.begin(), gizmo.endpoints.end(), [axis](const auto& item) {
                    return item.axis == axis && item.sign > 0;
                });
            if (endpoint == gizmo.endpoints.end()) {
                label->setVisible(false);
                continue;
            }
            const int x = static_cast<int>(std::lround(endpoint->screen.x - parentX + 5));
            const int y = static_cast<int>(std::lround(endpoint->screen.y - parentY - 9));
            label->setCoord(std::clamp(x, 0, std::max(0, scenePanel_->getWidth() - 18)),
                            std::clamp(y, 0, std::max(0, scenePanel_->getHeight() - 18)),
                            18,
                            18);
            label->setVisible(true);
        }
        orientationModeLabel_->setCaption(camera_.orthographic ? "Ortho" : "Persp");
        orientationModeLabel_->setCoord(
            static_cast<int>(gizmo.rect.x - parentX + gizmo.rect.width * .5f - 25),
            static_cast<int>(gizmo.rect.y - parentY + gizmo.rect.height - 25),
            50,
            18);
        orientationModeLabel_->setVisible(true);
    }

    // Center mode follows the combined world-space bounds of the selected object
    // and its descendants, matching the ImGuizmo editor's pivot semantics.
    Vec3 selectionPivotWorld() {
        if (!world_.alive(selected_) || !world_.has<Transform>(selected_)) {
            return {};
        }
        const Vec3 origin = world_.get<Transform>(selected_).position;
        if (!centerPivot_) {
            return origin;
        }
        if (pivotBoundsRoot_ != assets_.root || pivotBoundsRevision_ != modelAssetRevision) {
            pivotModelBounds_.clear();
            pivotBoundsRoot_ = assets_.root;
            pivotBoundsRevision_ = modelAssetRevision;
        }
        bool haveBounds = false;
        Vec3 low{}, high{};
        auto include = [&](Vec3 point) {
            if (!haveBounds) {
                low = high = point;
                haveBounds = true;
                return;
            }
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {
                std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        };
        for (const Entity entity : world_.entities()) {
            Entity ancestor = entity;
            unsigned depth = 0;
            while (ancestor != selected_ && ancestor != Entity{} && depth++ < 128) {
                ancestor = getParent(world_, ancestor);
            }
            if (ancestor != selected_ || !world_.has<Transform>(entity)) {
                continue;
            }
            const auto& pose = world_.get<Transform>(entity);
            if (const auto* terrain = world_.tryGet<Terrain>(entity);
                terrain && terrain->data && !terrain->data->heights.empty()) {
                const auto& data = *terrain->data;
                const auto heights = std::minmax_element(data.heights.begin(), data.heights.end());
                for (int corner = 0; corner < 8; ++corner) {
                    const Vec3 local{corner & 1 ? data.size : 0.0f,
                                     corner & 2 ? *heights.second : *heights.first,
                                     corner & 4 ? data.size : 0.0f};
                    include(pose.position + rotateVector(pose.rotation, local * pose.scale));
                }
            }
            const auto* mesh = world_.tryGet<MeshRenderer>(entity);
            if (!mesh) {
                continue;
            }
            Vec3 meshLow{}, meshHigh{};
            bool valid = false;
            if (!mesh->model.empty() && !assets_.root.empty()) {
                auto cached = pivotModelBounds_.find(mesh->model);
                if (cached == pivotModelBounds_.end()) {
                    PivotMeshBounds bounds;
                    bool ready = false;
                    try {
                        ready = renderer_.modelBounds(
                            assets_, mesh->model, bounds.low, bounds.high, 0, true);
                        bounds.valid = ready;
                    } catch (const std::exception&) {
                        ready = true;
                    }
                    if (ready) {
                        cached = pivotModelBounds_.emplace(mesh->model, bounds).first;
                    }
                }
                if (cached != pivotModelBounds_.end()) {
                    valid = cached->second.valid;
                    meshLow = cached->second.low;
                    meshHigh = cached->second.high;
                }
            } else if (mesh->model.empty()) {
                valid = renderer_.meshBounds(mesh->mesh, meshLow, meshHigh);
            }
            if (!valid) {
                continue;
            }
            for (int corner = 0; corner < 8; ++corner) {
                const Vec3 local{corner & 1 ? meshHigh.x : meshLow.x,
                                 corner & 2 ? meshHigh.y : meshLow.y,
                                 corner & 4 ? meshHigh.z : meshLow.z};
                include(pose.position + rotateVector(pose.rotation, local * pose.scale));
            }
        }
        return haveBounds ? (low + high) * .5f : origin;
    }

    TransformGizmo transformGizmo() {
        TransformGizmo result;
        if (!world_.alive(selected_) || !world_.has<Transform>(selected_) ||
            sceneRect_.height <= 0) {
            return result;
        }
        const auto& transform = world_.get<Transform>(selected_);
        if (transformDragging_ && transformDragEntity_ == selected_) {
            result.pivot = transformDragPivot_;
            if (transformTool_ == SceneTransformTool::Move) {
                result.pivot = result.pivot + transformDragAxisVector_ * transformDragLastDelta_;
            }
        } else {
            result.pivot = selectionPivotWorld();
        }
        const Vec3 eye = camera_.position();
        const Vec3 forward = normalize(camera_.target - eye);
        const float depth = dot(result.pivot - eye, forward);
        if (!(depth > .1f)) {
            return result;
        }
        const float viewportHeight = camera_.orthographic
                                         ? 2.0f * camera_.halfHeight()
                                         : 2.0f * depth * std::tan(camera_.fieldOfView * .5f);
        result.length = std::clamp(viewportHeight * (42.0f / sceneRect_.height), .05f, 2000.0f);
        for (int axis = 0; axis < 3; ++axis) {
            Vec3 direction = axisVector(axis);
            if (transformTool_ == SceneTransformTool::Scale) {
                direction = rotateVector(transform.rotation, direction);
            }
            result.axes[axis] = normalize(direction);
        }
        result.valid = std::isfinite(result.length) && result.length > 0;
        return result;
    }

    bool projectToScene(Vec3 point, float aspect, ScreenPoint& screen) const {
        const Vec3 forward = normalize(camera_.target - camera_.position());
        if (dot(point - camera_.position(), forward) <= .01f || sceneRect_.width <= 0 ||
            sceneRect_.height <= 0) {
            return false;
        }
        try {
            const Vec3 ndc = projectCameraPoint(camera_.viewProjection(aspect), point);
            if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y) || !std::isfinite(ndc.z) ||
                ndc.z < -1.1f || ndc.z > 1.1f) {
                return false;
            }
            screen = {sceneRect_.x + (ndc.x + 1.0f) * .5f * sceneRect_.width,
                      sceneRect_.y + (1.0f - ndc.y) * .5f * sceneRect_.height,
                      true};
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }

    static float pointSegmentDistanceSquared(ScreenPoint point,
                                             ScreenPoint start,
                                             ScreenPoint end,
                                             float& along) {
        if (!point.valid || !start.valid || !end.valid) {
            along = 0;
            return std::numeric_limits<float>::max();
        }
        const float dx = end.x - start.x, dy = end.y - start.y;
        const float lengthSquared = dx * dx + dy * dy;
        along =
            lengthSquared > 1e-6f
                ? std::clamp(((point.x - start.x) * dx + (point.y - start.y) * dy) / lengthSquared,
                             0.0f,
                             1.0f)
                : 0.0f;
        const float ex = point.x - (start.x + along * dx);
        const float ey = point.y - (start.y + along * dy);
        return ex * ex + ey * ey;
    }

    std::pair<Vec3, Vec3> rotationRingBasis(Vec3 axis) const {
        const Vec3 reference = std::abs(axis.y) < .9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        const Vec3 first = normalize(cross(axis, reference));
        return {first, normalize(cross(axis, first))};
    }

    Vec3 rotationRingPoint(Vec3 pivot, Vec3 axis, float radius, float angle) const {
        const auto [first, second] = rotationRingBasis(axis);
        return pivot + (first * std::cos(angle) + second * std::sin(angle)) * radius;
    }

    int pickTransformHandle(float x, float y) {
        if (!sceneRect_.contains(x, y) || !world_.alive(selected_) || playRuntime_.active()) {
            return -1;
        }
        const auto gizmo = transformGizmo();
        if (!gizmo.valid) {
            return -1;
        }
        const float aspect = sceneRect_.width / sceneRect_.height;
        const ScreenPoint mouse{x, y, true};
        if (transformTool_ == SceneTransformTool::Rotate) {
            int best = -1;
            float bestDistance = 10.0f * 10.0f;
            constexpr int segments = 72;
            for (int axis = 0; axis < 3; ++axis) {
                for (int segment = 0; segment < segments; ++segment) {
                    const float a = 2.0f * kPi * segment / segments;
                    const float b = 2.0f * kPi * (segment + 1) / segments;
                    ScreenPoint start, end;
                    if (!projectToScene(
                            rotationRingPoint(gizmo.pivot, gizmo.axes[axis], gizmo.length, a),
                            aspect,
                            start) ||
                        !projectToScene(
                            rotationRingPoint(gizmo.pivot, gizmo.axes[axis], gizmo.length, b),
                            aspect,
                            end)) {
                        continue;
                    }
                    float along = 0;
                    const float distance = pointSegmentDistanceSquared(mouse, start, end, along);
                    if (distance <= bestDistance) {
                        bestDistance = distance;
                        best = axis;
                    }
                }
            }
            return best;
        }
        ScreenPoint origin;
        if (!projectToScene(gizmo.pivot, aspect, origin)) {
            return -1;
        }
        int best = -1;
        float bestDistance = 9.0f * 9.0f;
        for (int axis = 0; axis < 3; ++axis) {
            ScreenPoint end;
            if (!projectToScene(gizmo.pivot + gizmo.axes[axis] * gizmo.length, aspect, end)) {
                continue;
            }
            float along = 0;
            const float distance = pointSegmentDistanceSquared(mouse, origin, end, along);
            if (along >= .16f && distance <= bestDistance) {
                bestDistance = distance;
                best = axis;
            }
        }
        return best;
    }

    bool rayAxisParameter(float x, float y, float& parameter) const {
        if (!transformDragScreenOrigin_.valid || !transformDragScreenEnd_.valid ||
            sceneRect_.width <= 0 || sceneRect_.height <= 0) {
            return false;
        }
        const Ray ray = camera_.rayThrough((x - sceneRect_.x) / sceneRect_.width,
                                           (y - sceneRect_.y) / sceneRect_.height,
                                           sceneRect_.width / sceneRect_.height);
        const Vec3 direction = normalize(ray.direction);
        const Vec3 between = ray.origin - transformDragPivot_;
        const float alignment = dot(direction, transformDragAxisVector_);
        const float denominator = 1.0f - alignment * alignment;
        if (denominator > 1e-4f) {
            parameter =
                (dot(transformDragAxisVector_, between) - alignment * dot(direction, between)) /
                denominator;
            return std::isfinite(parameter);
        }
        float along = 0;
        const float ignored = pointSegmentDistanceSquared(
            {x, y, true}, transformDragScreenOrigin_, transformDragScreenEnd_, along);
        (void)ignored;
        parameter = along * transformDragLength_;
        return std::isfinite(parameter);
    }

    bool rayPlaneVector(float x, float y, Vec3& vector) const {
        if (sceneRect_.width <= 0 || sceneRect_.height <= 0) {
            return false;
        }
        const Ray ray = camera_.rayThrough((x - sceneRect_.x) / sceneRect_.width,
                                           (y - sceneRect_.y) / sceneRect_.height,
                                           sceneRect_.width / sceneRect_.height);
        const float denominator = dot(ray.direction, transformDragAxisVector_);
        if (std::abs(denominator) < 1e-5f) {
            return false;
        }
        const float distance =
            dot(transformDragPivot_ - ray.origin, transformDragAxisVector_) / denominator;
        if (distance < 0 && !camera_.orthographic) {
            return false;
        }
        const Vec3 point = ray.origin + ray.direction * distance;
        const Vec3 offset = point - transformDragPivot_;
        if (dot(offset, offset) < 1e-8f) {
            return false;
        }
        vector = normalize(offset);
        return true;
    }

    bool beginTransformDrag(int axis, float x, float y) {
        if (axis < 0 || axis >= 3 || !world_.alive(selected_) ||
            !world_.has<Transform>(selected_)) {
            return false;
        }
        const auto gizmo = transformGizmo();
        if (!gizmo.valid) {
            return false;
        }
        transformDragEntity_ = selected_;
        transformDragAxis_ = axis;
        transformDragPivot_ = gizmo.pivot;
        transformDragAxisVector_ = gizmo.axes[axis];
        transformDragLength_ = gizmo.length;
        transformDragStart_ = world_.get<Transform>(selected_);
        transformDragLastDelta_ = 0;
        transformDragChanged_ = false;
        if (transformTool_ == SceneTransformTool::Rotate) {
            if (!rayPlaneVector(x, y, transformDragStartVector_)) {
                transformDragEntity_ = {};
                transformDragAxis_ = -1;
                return false;
            }
        } else {
            const float aspect = sceneRect_.width / sceneRect_.height;
            if (!projectToScene(transformDragPivot_, aspect, transformDragScreenOrigin_) ||
                !projectToScene(transformDragPivot_ +
                                    transformDragAxisVector_ * transformDragLength_,
                                aspect,
                                transformDragScreenEnd_) ||
                !rayAxisParameter(x, y, transformDragStartParameter_)) {
                transformDragEntity_ = {};
                transformDragAxis_ = -1;
                return false;
            }
        }
        if (history_) {
            history_->commit(world_, selected_);
        }
        transformDragging_ = true;
        sceneClick_ = false;
        return true;
    }

    void updateTransformDrag(float x, float y) {
        if (!transformDragging_ || !world_.alive(transformDragEntity_) ||
            !world_.has<Transform>(transformDragEntity_)) {
            finishTransformDrag();
            return;
        }
        Transform candidate = transformDragStart_;
        if (transformTool_ == SceneTransformTool::Rotate) {
            Vec3 currentVector;
            if (!rayPlaneVector(x, y, currentVector)) {
                return;
            }
            const float sine =
                dot(transformDragAxisVector_, cross(transformDragStartVector_, currentVector));
            const float cosine =
                std::clamp(dot(transformDragStartVector_, currentVector), -1.0f, 1.0f);
            const float angle = std::atan2(sine, cosine);
            const Quat delta = axisAngle(transformDragAxisVector_, angle);
            candidate.position =
                transformDragPivot_ +
                rotateVector(delta, transformDragStart_.position - transformDragPivot_);
            candidate.rotation = composeRotation(delta, transformDragStart_.rotation);
        } else {
            float parameter = 0;
            if (!rayAxisParameter(x, y, parameter)) {
                return;
            }
            const float delta = parameter - transformDragStartParameter_;
            transformDragLastDelta_ = delta;
            if (transformTool_ == SceneTransformTool::Move) {
                candidate.position =
                    transformDragStart_.position + transformDragAxisVector_ * delta;
            } else {
                const float factor =
                    std::clamp(1.0f + delta / std::max(transformDragLength_, .01f), .05f, 100.0f);
                auto signedScale = [factor](float value) {
                    const float sign = value < 0 ? -1.0f : 1.0f;
                    return sign * std::clamp(std::abs(value * factor), .05f, 100.0f);
                };
                if (transformDragAxis_ == 0) {
                    candidate.scale.x = signedScale(transformDragStart_.scale.x);
                } else if (transformDragAxis_ == 1) {
                    candidate.scale.y = signedScale(transformDragStart_.scale.y);
                } else {
                    candidate.scale.z = signedScale(transformDragStart_.scale.z);
                }
                const Quat inverse{-transformDragStart_.rotation.x,
                                   -transformDragStart_.rotation.y,
                                   -transformDragStart_.rotation.z,
                                   transformDragStart_.rotation.w};
                Vec3 localPivot =
                    rotateVector(inverse, transformDragPivot_ - transformDragStart_.position);
                localPivot = {std::abs(transformDragStart_.scale.x) > 1e-6f
                                  ? localPivot.x / transformDragStart_.scale.x
                                  : 0.0f,
                              std::abs(transformDragStart_.scale.y) > 1e-6f
                                  ? localPivot.y / transformDragStart_.scale.y
                                  : 0.0f,
                              std::abs(transformDragStart_.scale.z) > 1e-6f
                                  ? localPivot.z / transformDragStart_.scale.z
                                  : 0.0f};
                candidate.position = transformDragPivot_ -
                                     rotateVector(candidate.rotation, localPivot * candidate.scale);
            }
        }
        const auto& current = world_.get<Transform>(transformDragEntity_);
        if (candidate.position != current.position || candidate.rotation != current.rotation ||
            candidate.scale != current.scale) {
            world_.get<Transform>(transformDragEntity_) = candidate;
            updateHierarchy(world_);
            transformDragChanged_ = true;
        }
    }

    void finishTransformDrag() {
        if (!transformDragging_) {
            return;
        }
        const bool changed = transformDragChanged_;
        transformDragging_ = false;
        transformDragAxis_ = -1;
        transformDragEntity_ = {};
        transformDragChanged_ = false;
        if (changed) {
            if (history_) {
                history_->commit(world_, selected_);
            }
            hierarchyDirty_ = true;
            refreshInspector(true);
            setStatus("Transform updated. Undo is available with Ctrl+Z.");
        }
    }

    void drawTransformGizmo(const Mat4& viewProjection) {
        if (playRuntime_.active()) {
            return;
        }
        const auto gizmo = transformGizmo();
        if (!gizmo.valid) {
            return;
        }
        const Vec3 cameraFacing = normalize(camera_.position() - gizmo.pivot);
        if (transformTool_ == SceneTransformTool::Rotate) {
            constexpr int segments = 72;
            for (int axis = 0; axis < 3; ++axis) {
                MeshData ring;
                ring.topology = MeshData::Topology::Lines;
                for (int segment = 0; segment < segments; ++segment) {
                    const float a = 2.0f * kPi * segment / segments;
                    const float b = 2.0f * kPi * (segment + 1) / segments;
                    appendLine(ring,
                               rotationRingPoint(gizmo.pivot, gizmo.axes[axis], gizmo.length, a),
                               rotationRingPoint(gizmo.pivot, gizmo.axes[axis], gizmo.length, b));
                }
                renderer_.drawEditorLines(ring, viewProjection, axisColour(axis), 2.0f);
            }
        } else {
            for (int axis = 0; axis < 3; ++axis) {
                const Vec3 direction = gizmo.axes[axis];
                const Vec3 end = gizmo.pivot + direction * gizmo.length;
                MeshData handle;
                handle.topology = MeshData::Topology::Lines;
                appendLine(handle, gizmo.pivot, end);
                if (transformTool_ == SceneTransformTool::Move) {
                    Vec3 side = cross(direction, cameraFacing);
                    if (dot(side, side) < 1e-6f) {
                        side = cross(direction, camera_.up());
                    }
                    side = normalize(side) * (gizmo.length * .065f);
                    const Vec3 back = direction * (gizmo.length * .14f);
                    appendLine(handle, end, end - back + side);
                    appendLine(handle, end, end - back - side);
                } else {
                    const Vec3 right = camera_.right() * (gizmo.length * .065f);
                    const Vec3 up = camera_.up() * (gizmo.length * .065f);
                    appendLine(handle, end - right - up, end + right - up);
                    appendLine(handle, end + right - up, end + right + up);
                    appendLine(handle, end + right + up, end - right + up);
                    appendLine(handle, end - right + up, end - right - up);
                }
                renderer_.drawEditorLines(handle, viewProjection, axisColour(axis), 2.5f);
            }
        }
        MeshData center;
        center.topology = MeshData::Topology::Lines;
        const Vec3 right = camera_.right() * (gizmo.length * .055f);
        const Vec3 up = camera_.up() * (gizmo.length * .055f);
        appendLine(center, gizmo.pivot - right, gizmo.pivot + right);
        appendLine(center, gizmo.pivot - up, gizmo.pivot + up);
        renderer_.drawEditorLines(center, viewProjection, {.95f, .96f, 1.0f}, 2.5f);
    }

    Mat4 overlayProjection(int width, int height) const {
        Mat4 projection{};
        projection.m[0] = 2.0f / std::max(1, width);
        projection.m[5] = 2.0f / std::max(1, height);
        projection.m[10] = 1.0f;
        projection.m[12] = -1.0f;
        projection.m[13] = -1.0f;
        projection.m[15] = 1.0f;
        return projection;
    }

    void
    drawOrientationGizmo(int left, int bottom, int width, int height, float scaleX, float scaleY) {
        const OrientationGizmo gizmo = orientationGizmo();
        updateOrientationLabels(playRuntime_.active() ? OrientationGizmo{} : gizmo);
        if (!gizmo.valid || playRuntime_.active()) {
            return;
        }
        glViewport(left, bottom, width, height);
        glDisable(GL_SCISSOR_TEST);
        const Mat4 projection = overlayProjection(width, height);
        const auto toViewport = [&](ScreenPoint point) {
            return Vec3{
                (point.x - sceneRect_.x) * scaleX, height - (point.y - sceneRect_.y) * scaleY, 0};
        };
        const Vec3 center = toViewport({gizmo.centerX, gizmo.centerY, true});
        const float circleRadius = 6.0f * (scaleX + scaleY) * .5f;
        for (const auto& endpoint : gizmo.endpoints) {
            const Vec3 end = toViewport(endpoint.screen);
            MeshData lines;
            lines.topology = MeshData::Topology::Lines;
            appendLine(lines, center, end);
            constexpr int segments = 14;
            for (int segment = 0; segment < segments; ++segment) {
                const float a = 2.0f * kPi * segment / segments;
                const float b = 2.0f * kPi * (segment + 1) / segments;
                appendLine(lines,
                           end + Vec3{std::cos(a) * circleRadius, std::sin(a) * circleRadius, 0},
                           end + Vec3{std::cos(b) * circleRadius, std::sin(b) * circleRadius, 0});
            }
            const Vec3 colour =
                endpoint.sign > 0 ? axisColour(endpoint.axis) : Vec3{.63f, .66f, .71f};
            renderer_.drawEditorLines(lines, projection, colour, endpoint.sign > 0 ? 2.8f : 2.0f);
        }
        MeshData cube;
        cube.topology = MeshData::Topology::Lines;
        constexpr float half = 5.5f;
        const Vec3 tl{center.x - half, center.y - half, 0};
        const Vec3 tr{center.x + half, center.y - half, 0};
        const Vec3 br{center.x + half, center.y + half, 0};
        const Vec3 bl{center.x - half, center.y + half, 0};
        appendLine(cube, tl, tr);
        appendLine(cube, tr, br);
        appendLine(cube, br, bl);
        appendLine(cube, bl, tl);
        renderer_.drawEditorLines(cube, projection, {.86f, .89f, .94f}, 2.0f);
    }

    void handleMouseDown(const SDL_MouseButtonEvent& event) {
        if (!editorMode_ || playRuntime_.active()) {
            return;
        }
        if (event.button == SDL_BUTTON_RIGHT) {
            const float x = static_cast<float>(event.x);
            const float y = static_cast<float>(event.y);
            const bool inHierarchy =
                x >= hierarchyList_->getAbsoluteLeft() && y >= hierarchyList_->getAbsoluteTop() &&
                x < hierarchyList_->getAbsoluteLeft() + hierarchyList_->getWidth() &&
                y < hierarchyList_->getAbsoluteTop() + hierarchyList_->getHeight();
            if (inHierarchy && hierarchyRowAt(x, y) == MyGUI::ITEM_NONE) {
                showHierarchyContextMenu(MyGUI::ITEM_NONE, x, y, true);
            }
        }
        if (event.button == SDL_BUTTON_LEFT && orientationWidgetContains(event.x, event.y)) {
            sceneOrientation_ = true;
            orientationPressX_ = event.x;
            orientationPressY_ = event.y;
            sceneClick_ = false;
            return;
        }
        if (!sceneRect_.contains(event.x, event.y)) {
            return;
        }
        if (event.button == SDL_BUTTON_LEFT) {
            const int transformAxis = pickTransformHandle(event.x, event.y);
            if (transformAxis >= 0 && beginTransformDrag(transformAxis, event.x, event.y)) {
                return;
            }
            sceneClick_ = true;
            pressX_ = event.x;
            pressY_ = event.y;
        } else if (event.button == SDL_BUTTON_RIGHT) {
            sceneOrbit_ = true;
        } else if (event.button == SDL_BUTTON_MIDDLE) {
            scenePan_ = true;
        }
    }

    void handleMouseUp(const SDL_MouseButtonEvent& event) {
        if (event.button == SDL_BUTTON_LEFT && hierarchyDragCandidate_) {
            if (hierarchyDragActive_ && !playRuntime_.active()) {
                dropHierarchyObject(event.x, event.y);
            }
            hierarchyDragCandidate_ = false;
            hierarchyDragActive_ = false;
            hierarchyDragSource_ = {};
            if (!playRuntime_.active()) {
                return;
            }
        }
        if (playRuntime_.active()) {
            if (event.button == SDL_BUTTON_LEFT) {
                sceneClick_ = false;
            } else if (event.button == SDL_BUTTON_RIGHT) {
                sceneOrbit_ = false;
            } else if (event.button == SDL_BUTTON_MIDDLE) {
                scenePan_ = false;
            }
            return;
        }
        if (event.button == SDL_BUTTON_LEFT && sceneOrientation_) {
            const bool click =
                std::hypot(event.x - orientationPressX_, event.y - orientationPressY_) <= 5.0f;
            sceneOrientation_ = false;
            if (click) {
                const auto gizmo = orientationGizmo();
                if (orientationCenterHit(event.x, event.y, gizmo)) {
                    camera_.orthographic = !camera_.orthographic;
                } else {
                    const int hit = orientationAxisHit(event.x, event.y, gizmo);
                    if (hit >= 0) {
                        const auto& endpoint = gizmo.endpoints[static_cast<std::size_t>(hit)];
                        camera_.snapAxis(endpoint.axis, endpoint.sign);
                    }
                }
            }
            return;
        }
        if (event.button == SDL_BUTTON_LEFT && transformDragging_) {
            finishTransformDrag();
            return;
        }
        if (event.button == SDL_BUTTON_LEFT && sceneClick_) {
            const bool click = sceneRect_.contains(event.x, event.y) &&
                               std::hypot(event.x - pressX_, event.y - pressY_) <= 5.0f;
            sceneClick_ = false;
            if (click) {
                selectScenePoint(event.x, event.y);
            }
        } else if (event.button == SDL_BUTTON_RIGHT) {
            sceneOrbit_ = false;
        } else if (event.button == SDL_BUTTON_MIDDLE) {
            scenePan_ = false;
        }
    }

    void handleMouseMotion(const SDL_MouseMotionEvent& event) {
        if (!editorMode_ || playRuntime_.active()) {
            hierarchyDragCandidate_ = hierarchyDragActive_ = false;
            hierarchyDragSource_ = {};
            return;
        }
        if (sceneOrientation_) {
            if ((event.state & SDL_BUTTON_LMASK) == 0) {
                sceneOrientation_ = false;
            } else if (std::hypot(event.x - orientationPressX_, event.y - orientationPressY_) >
                       5.0f) {
                camera_.yaw -= event.xrel * .01f;
                camera_.pitch =
                    std::clamp(camera_.pitch + event.yrel * .01f, radians(-89.0f), radians(89.0f));
            }
            return;
        }
        if (transformDragging_) {
            if ((event.state & SDL_BUTTON_LMASK) == 0) {
                finishTransformDrag();
            } else {
                updateTransformDrag(event.x, event.y);
            }
            return;
        }
        if (hierarchyDragCandidate_) {
            if ((event.state & SDL_BUTTON_LMASK) == 0) {
                hierarchyDragCandidate_ = hierarchyDragActive_ = false;
                hierarchyDragSource_ = {};
            } else if (!hierarchyDragActive_ &&
                       std::hypot(event.x - hierarchyDragX_, event.y - hierarchyDragY_) > 5.0f) {
                hierarchyDragActive_ = true;
                setStatus("Drag over an object to make it a child, or the level root to unparent.");
            }
        }
        if (sceneClick_ && std::hypot(event.x - pressX_, event.y - pressY_) > 5.0f) {
            sceneClick_ = false;
        }
        if (sceneOrbit_) {
            camera_.look(event.xrel, event.yrel);
        }
        if (scenePan_) {
            const float scale = std::max(camera_.distance, .1f) * .002f;
            camera_.target = camera_.target + camera_.right() * (-event.xrel * scale) +
                             camera_.up() * (event.yrel * scale);
        }
    }

    void handleMouseWheel(const SDL_MouseWheelEvent& event) {
        if (!editorMode_ || playRuntime_.active() ||
            !sceneRect_.contains(event.mouse_x, event.mouse_y)) {
            return;
        }
        const float direction = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        camera_.zoom(direction * event.y * scrollZoomSpeed_);
    }

    void selectScenePoint(float x, float y) {
        if (sceneRect_.width <= 0 || sceneRect_.height <= 0) {
            return;
        }
        const float nx = (x - sceneRect_.x) / sceneRect_.width;
        const float ny = (y - sceneRect_.y) / sceneRect_.height;
        const float aspect = sceneRect_.width / sceneRect_.height;
        const Ray ray = camera_.rayThrough(nx, ny, aspect);
        float nearest = 100000.0f;
        selected_ = ScenePicking::pick(world_, assets_, ray, nearest);
        syncHierarchySelection(world_, selected_);
        refreshHierarchy();
        refreshInspector(true);
        setStatus(world_.alive(selected_) ? "Selected scene object." : "Selection cleared.");
    }

    void drawScene(int windowWidth, int windowHeight, int pixelWidth, int pixelHeight) {
        if (sceneRect_.width <= 0 || sceneRect_.height <= 0) {
            updateOrientationLabels(OrientationGizmo{});
            sceneOrientation_ = false;
            finishTransformDrag();
            return;
        }
        const float scaleX = static_cast<float>(pixelWidth) / std::max(1, windowWidth);
        const float scaleY = static_cast<float>(pixelHeight) / std::max(1, windowHeight);
        const int left = static_cast<int>(sceneRect_.x * scaleX);
        const int top = static_cast<int>(sceneRect_.y * scaleY);
        const int width =
            std::max(1, static_cast<int>((sceneRect_.x + sceneRect_.width) * scaleX) - left);
        const int height =
            std::max(1, static_cast<int>((sceneRect_.y + sceneRect_.height) * scaleY) - top);
        const int bottom = std::max(0, pixelHeight - top - height);
        const float aspect = static_cast<float>(width) / height;
        const Mat4 viewProjection = camera_.viewProjection(aspect);
        renderer_.draw(world_,
                       viewProjection,
                       width,
                       height,
                       camera_.position(),
                       left,
                       bottom,
                       true,
                       nullptr,
                       0,
                       {},
                       false,
                       false,
                       true);
        renderer_.drawEditorGrid(gridSettings_, viewProjection);
        if (showGameColliders_) {
            world_.each<Transform, Collider>([&](Entity entity,
                                                 const Transform& transform,
                                                 const Collider& collider) {
                renderer_.drawCollider(
                    transform, effectiveCollider(world_, entity, collider), viewProjection, .8f);
            });
        } else if (world_.alive(selected_)) {
            const auto* transform = world_.tryGet<Transform>(selected_);
            const auto* collider = world_.tryGet<Collider>(selected_);
            if (transform && collider) {
                renderer_.drawCollider(*transform,
                                       effectiveCollider(world_, selected_, *collider),
                                       viewProjection,
                                       .8f);
            }
        }
        drawTransformGizmo(viewProjection);
        drawOrientationGizmo(left, bottom, width, height, scaleX, scaleY);
    }

    void drawGame(int windowWidth, int windowHeight, int pixelWidth, int pixelHeight) {
        if (!panelVisible_[6] || !centerTabs_ || centerTabs_->getIndexSelected() != 1 ||
            gameRect_.width <= 0 || gameRect_.height <= 0) {
            return;
        }
        const float scaleX = static_cast<float>(pixelWidth) / std::max(1, windowWidth);
        const float scaleY = static_cast<float>(pixelHeight) / std::max(1, windowHeight);
        const int left = static_cast<int>(gameRect_.x * scaleX);
        const int top = static_cast<int>(gameRect_.y * scaleY);
        const int width =
            std::max(1, static_cast<int>((gameRect_.x + gameRect_.width) * scaleX) - left);
        const int height =
            std::max(1, static_cast<int>((gameRect_.y + gameRect_.height) * scaleY) - top);
        const Entity entity = activeCamera(world_);
        if (entity == Entity{}) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(left, std::max(0, pixelHeight - top - height), width, height);
            glClearColor(.1f, .11f, .13f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            gameHint_->setCaption("No active camera available");
            return;
        }

        try {
            Camera gameCamera = world_.get<Camera>(entity);
            gameCamera.aspect = static_cast<float>(width) / height;
            const Transform pose = recoilCameraPose(world_, entity, world_.get<Transform>(entity));
            const Mat4 viewProjection = cameraMatrix(pose, gameCamera);
            const int viewportX = left + static_cast<int>(gameCamera.viewportX * width);
            const int viewportTop = top + static_cast<int>(gameCamera.viewportY * height);
            const int viewportWidth =
                std::max(1, static_cast<int>(gameCamera.viewportWidth * width));
            const int viewportHeight =
                std::max(1, static_cast<int>(gameCamera.viewportHeight * height));
            const int viewportY = std::max(0, pixelHeight - viewportTop - viewportHeight);
            const auto* effects = world_.tryGet<CameraEffects>(entity);
            const auto key = (std::uint64_t(entity.generation) << 32) | entity.index;
            renderer_.draw(world_,
                           viewProjection,
                           viewportWidth,
                           viewportHeight,
                           cameraEye(pose, gameCamera),
                           viewportX,
                           viewportY,
                           false,
                           effects,
                           key,
                           {},
                           false,
                           false,
                           true);
            if (showGameColliders_) {
                world_.each<Transform, Collider>([&](Entity colliderEntity,
                                                     const Transform& transform,
                                                     const Collider& collider) {
                    renderer_.drawCollider(transform,
                                           effectiveCollider(world_, colliderEntity, collider),
                                           viewProjection);
                });
            }
            gameHint_->setCaption(playRuntime_.active()
                                      ? (playRuntime_.playing()
                                             ? "PLAYING — F5 Play   F6 Pause/Resume   F7 Stop"
                                             : "PAUSED — F6 Resume   F7 Stop")
                                      : "Game view renders through the active scene Camera.");
        } catch (const std::exception& error) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(left, std::max(0, pixelHeight - top - height), width, height);
            glClearColor(.1f, .1f, .1f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            gameHint_->setCaption("Game rendering failed: " + std::string(error.what()));
            setStatus("Game rendering failed: " + std::string(error.what()));
        }
    }
};

} // namespace

bool runMyGuiFrontend(SDL_Window* window, Renderer& renderer, bool smokeTest) {
    StbMyGuiImageLoader imageLoader;
    MyGUI::OpenGL3Platform platform;
    std::unique_ptr<MyGUI::Gui> gui;
    bool platformReady = false;
    bool guiReady = false;
    bool textInput = false;
    bool cursorHidden = false;
    try {
        // OpenGL3Platform loads its built-in shaders during initialise(), so the
        // MyGUI data path must be registered before the platform is brought up.
        platform.getDataManagerPtr()->addResourceLocation(myGuiResourceDirectory(), false);
        platform.initialise(&imageLoader, std::string_view{});
        platformReady = true;
        gui = std::make_unique<MyGUI::Gui>();
        gui->setDpiScale(1.0f);
        gui->initialise("MyGUI_Core.xml");
        guiReady = true;
        MyGUI::PointerManager::getInstance().setVisible(true);
        textInput = SDL_StartTextInput(window);
        cursorHidden = SDL_HideCursor();

        MyGuiEditorApp app(window, renderer, *gui, platform, smokeTest);
        const bool result = app.run();

        if (textInput) {
            SDL_StopTextInput(window);
        }
        if (cursorHidden) {
            SDL_ShowCursor();
        }
        gui->shutdown();
        guiReady = false;
        platform.shutdown();
        platformReady = false;
        return result;
    } catch (const std::exception& error) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "MyGUI frontend: %s", error.what());
        if (textInput) {
            SDL_StopTextInput(window);
        }
        if (cursorHidden) {
            SDL_ShowCursor();
        }
        if (guiReady) {
            gui->shutdown();
        }
        if (platformReady) {
            platform.shutdown();
        }
        return false;
    }
}
