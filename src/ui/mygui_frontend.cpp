#include "ui/mygui_frontend.hpp"

#include "assets/assets.hpp"
#include "core/components.hpp"
#include "core/hierarchy.hpp"
#include "editor/editor_history.hpp"
#include "editor/recent_projects.hpp"
#include "editor/rotation_editor.hpp"
#include "editor/scene_picking.hpp"
#include "editor/selection.hpp"
#include "levels/level_system.hpp"
#include "platform/project_dialog.hpp"
#include "project/project_assets.hpp"
#include "project/project_creation.hpp"
#include "project/project_document.hpp"
#include "project/project_io.hpp"
#include "rendering/renderer.hpp"
#include "scene/camera.hpp"
#include "scene/editor_grid.hpp"
#include "terrain/terrain_io.hpp"
#include "ui/mygui_input_bridge.hpp"

#include <MyGUI_Button.h>
#include <MyGUI_ComboBox.h>
#include <MyGUI_EditBox.h>
#include <MyGUI_Gui.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_ListBox.h>
#include <MyGUI_OpenGL3Platform.h>
#include <MyGUI_PointerManager.h>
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
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr const char* kFontName = "DejaVuSansFontGenerated_15";
constexpr int kToolbarHeight = 78;
constexpr int kFooterHeight = 25;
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
        auto lastHierarchyCheck = std::chrono::steady_clock::time_point{};
        int previousWidth = 0, previousHeight = 0;

        while (running) {
            const Uint64 frameStart = SDL_GetTicksNS();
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
                input_.process(event);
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
                    sceneClick_ = sceneOrbit_ = scenePan_ = false;
                    break;
                default:
                    break;
                }
            }
            if (!running) {
                break;
            }

            pollProjectDialog();
            renderer_.beginFrame();
            if (editorMode_ && levels_) {
                pollLevelTransition();
                const auto now = std::chrono::steady_clock::now();
                if (now - lastDirtyCheck >= std::chrono::milliseconds(250)) {
                    lastDirtyCheck = now;
                    dirty_ = projectDirty();
                    updateWindowTitle();
                }
                if (now - lastHierarchyCheck >= std::chrono::milliseconds(350)) {
                    lastHierarchyCheck = now;
                    if (hierarchyDirty_) {
                        rebuildHierarchy();
                    }
                }
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, pixelWidth, pixelHeight);
            glDisable(GL_SCISSOR_TEST);
            glClearColor(.035f, .045f, .065f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            if (editorMode_) {
                drawScene(windowWidth, windowHeight, pixelWidth, pixelHeight);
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

    World world_;
    ProjectIO::Meshes meshes_{};
    OrbitCamera camera_;
    GridSettings gridSettings_;
    AssetManager assets_;
    std::unique_ptr<LevelSystem> levels_;
    std::unique_ptr<EditorHistory> history_;
    RecentProjects recent_;
    ProjectDialog projectDialog_;
    MyGuiInputBridge input_;
    Entity selected_{};
    std::string currentProject_, reservedSource_, savedProjectState_, status_;
    bool dirty_ = false, hierarchyDirty_ = true, ignoreHierarchyChange_ = false,
         ignoreRecentChange_ = false, ignoreLevelChange_ = false;
    bool sceneClick_ = false, sceneOrbit_ = false, scenePan_ = false;
    float pressX_ = 0, pressY_ = 0;
    float scrollZoomSpeed_ = 1.0f;
    std::vector<Entity> hierarchyRows_;
    std::size_t recentSelection_ = 0;
    UiRect sceneRect_;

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

    MyGUI::Widget* toolbar_ = nullptr;
    MyGUI::Widget* hierarchyPanel_ = nullptr;
    MyGUI::Widget* inspectorPanel_ = nullptr;
    MyGUI::Widget* footer_ = nullptr;
    MyGUI::TextBox* projectTitle_ = nullptr;
    MyGUI::TextBox* hierarchyTitle_ = nullptr;
    MyGUI::TextBox* inspectorTitle_ = nullptr;
    MyGUI::TextBox* selectedTitle_ = nullptr;
    MyGUI::TextBox* positionTitle_ = nullptr;
    MyGUI::TextBox* inspectorHint_ = nullptr;
    MyGUI::TextBox* sceneHint_ = nullptr;
    MyGUI::TextBox* footerStatus_ = nullptr;
    MyGUI::Button* editorOpenButton_ = nullptr;
    MyGUI::Button* saveButton_ = nullptr;
    MyGUI::Button* saveLevelButton_ = nullptr;
    MyGUI::Button* newLevelButton_ = nullptr;
    MyGUI::Button* addCubeButton_ = nullptr;
    MyGUI::Button* deleteButton_ = nullptr;
    MyGUI::Button* resetViewButton_ = nullptr;
    MyGUI::Button* exitButton_ = nullptr;
    MyGUI::ComboBox* levelCombo_ = nullptr;
    MyGUI::EditBox* levelNameEdit_ = nullptr;
    MyGUI::ListBox* hierarchyList_ = nullptr;
    MyGUI::TextBox* axisLabels_[3]{};
    MyGUI::EditBox* positionEdits_[3]{};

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
        result->setColour(colour);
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

    void createWidgets() {
        launcherScreen_ = gui_.createWidget<MyGUI::Widget>(
            "PanelEmpty", MyGUI::IntCoord(0, 0, 1, 1), MyGUI::Align::Stretch, "Main", "Launcher");
        launcherBackdrop_ = widget<MyGUI::Widget>(launcherScreen_, "PanelSkin", 0, 0, 1, 1);
        launcherBackdrop_->setColour(MyGUI::Colour(.035f, .047f, .071f, 1));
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
        toolbar_ =
            panel(editorScreen_, 0, 0, 1, kToolbarHeight, MyGUI::Colour(.055f, .071f, .10f, 1));
        hierarchyPanel_ = panel(
            editorScreen_, 0, kToolbarHeight, 230, 400, MyGUI::Colour(.045f, .058f, .082f, .98f));
        inspectorPanel_ = panel(
            editorScreen_, 900, kToolbarHeight, 300, 400, MyGUI::Colour(.045f, .058f, .082f, .98f));
        footer_ =
            panel(editorScreen_, 0, 600, 1, kFooterHeight, MyGUI::Colour(.025f, .034f, .052f, 1));

        projectTitle_ =
            label(editorScreen_, "Untitled", 12, 7, 245, 30, MyGUI::Colour(.85f, .91f, .99f, 1));
        editorOpenButton_ = button(editorScreen_, "Open", 265, 7, 74, 30);
        saveButton_ = button(editorScreen_, "Save", 345, 7, 74, 30);
        saveLevelButton_ = button(editorScreen_, "Save Level", 425, 7, 98, 30);
        exitButton_ = button(editorScreen_, "Exit", 1, 7, 72, 30);

        levelCombo_ = widget<MyGUI::ComboBox>(editorScreen_, "ComboBox", 12, 42, 170, 29);
        levelCombo_->setComboModeDrop(true);
        levelCombo_->setMaxListLength(12);
        levelNameEdit_ = widget<MyGUI::EditBox>(editorScreen_, "EditBox", 190, 42, 130, 29);
        levelNameEdit_->setCaption("New Level");
        levelNameEdit_->setFontName(kFontName);
        levelNameEdit_->setEditStatic(false);
        newLevelButton_ = button(editorScreen_, "Create Level", 328, 42, 104, 29);
        addCubeButton_ = button(editorScreen_, "Add Cube", 440, 42, 86, 29);
        deleteButton_ = button(editorScreen_, "Delete", 534, 42, 72, 29);
        resetViewButton_ = button(editorScreen_, "Frame All", 614, 42, 88, 29);

        hierarchyTitle_ = label(editorScreen_,
                                "HIERARCHY",
                                10,
                                kToolbarHeight + 7,
                                180,
                                26,
                                MyGUI::Colour(.58f, .76f, .98f, 1));
        hierarchyList_ =
            widget<MyGUI::ListBox>(editorScreen_, "ListBox", 8, kToolbarHeight + 36, 210, 400);
        hierarchyList_->setItemHeight(23);

        inspectorTitle_ = label(editorScreen_,
                                "INSPECTOR",
                                10,
                                kToolbarHeight + 7,
                                180,
                                26,
                                MyGUI::Colour(.58f, .76f, .98f, 1));
        selectedTitle_ = label(editorScreen_,
                               "No selection",
                               10,
                               kToolbarHeight + 36,
                               270,
                               28,
                               MyGUI::Colour(.92f, .93f, .96f, 1));
        positionTitle_ = label(editorScreen_,
                               "LOCAL POSITION",
                               10,
                               kToolbarHeight + 78,
                               270,
                               24,
                               MyGUI::Colour(.67f, .75f, .86f, 1));
        static const char* axisNames[] = {"X", "Y", "Z"};
        for (int axis = 0; axis < 3; ++axis) {
            axisLabels_[axis] = label(editorScreen_,
                                      axisNames[axis],
                                      10 + axis * 88,
                                      kToolbarHeight + 106,
                                      78,
                                      20,
                                      MyGUI::Colour(.65f, .72f, .83f, 1));
            positionEdits_[axis] = widget<MyGUI::EditBox>(
                editorScreen_, "EditBox", 10 + axis * 88, kToolbarHeight + 126, 78, 30);
            positionEdits_[axis]->setFontName(kFontName);
            positionEdits_[axis]->setEditStatic(false);
        }
        inspectorHint_ = label(editorScreen_,
                               "Press Enter to apply. Changes support Undo/Redo.",
                               10,
                               kToolbarHeight + 166,
                               270,
                               42,
                               MyGUI::Colour(.55f, .62f, .72f, 1));
        sceneHint_ = label(editorScreen_,
                           "LMB select   RMB orbit   MMB pan   Wheel zoom",
                           1,
                           1,
                           300,
                           26,
                           MyGUI::Colour(.82f, .88f, .96f, 1));
        footerStatus_ =
            label(editorScreen_, "Ready", 8, 1, 900, 23, MyGUI::Colour(.67f, .75f, .86f, 1));

        newProjectButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onNewProject);
        openProjectButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onOpenProject);
        openRecentButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onOpenRecent);
        editorOpenButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onOpenProject);
        saveButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onSaveProject);
        saveLevelButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onSaveLevel);
        newLevelButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onCreateLevel);
        addCubeButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onAddCube);
        deleteButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onDeleteSelected);
        resetViewButton_->eventMouseButtonClick +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onFrameAll);
        exitButton_->eventMouseButtonClick += MyGUI::newDelegate(this, &MyGuiEditorApp::onExit);
        recentList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onRecentSelection);
        hierarchyList_->eventListChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onHierarchySelection);
        levelCombo_->eventComboChangePosition +=
            MyGUI::newDelegate(this, &MyGuiEditorApp::onLevelSelection);
        for (auto* edit : positionEdits_) {
            edit->eventEditSelectAccept +=
                MyGUI::newDelegate(this, &MyGuiEditorApp::onPositionAccept);
        }

        editorScreen_->setVisible(false);
        refreshRecentList();
        layout(1280, 720);
        refreshHierarchy();
        refreshInspector(true);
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
        const float scaledWidth = static_cast<float>(width);
        int leftWidth = static_cast<int>(std::clamp(scaledWidth * .20f, 175.0f, 270.0f));
        int rightWidth = static_cast<int>(std::clamp(scaledWidth * .25f, 235.0f, 340.0f));
        if (width - leftWidth - rightWidth < 160) {
            leftWidth = std::max(145, width / 4);
            rightWidth = std::max(195, width / 3);
        }
        leftWidth = std::min(leftWidth, std::max(1, width - 1));
        rightWidth = std::min(rightWidth, std::max(1, width - leftWidth - 1));
        const int centreWidth = std::max(1, width - leftWidth - rightWidth);
        const int panelHeight = std::max(1, height - kToolbarHeight - kFooterHeight);
        toolbar_->setCoord(0, 0, width, kToolbarHeight);
        hierarchyPanel_->setCoord(0, kToolbarHeight, leftWidth, panelHeight);
        inspectorPanel_->setCoord(width - rightWidth, kToolbarHeight, rightWidth, panelHeight);
        footer_->setCoord(0, height - kFooterHeight, width, kFooterHeight);

        projectTitle_->setCoord(12, 7, 245, 30);
        editorOpenButton_->setCoord(265, 7, 74, 30);
        saveButton_->setCoord(345, 7, 74, 30);
        saveLevelButton_->setCoord(425, 7, 98, 30);
        exitButton_->setCoord(std::max(12, width - 84), 7, 72, 30);

        levelCombo_->setCoord(12, 42, 170, 29);
        levelNameEdit_->setCoord(190, 42, 130, 29);
        newLevelButton_->setCoord(328, 42, 104, 29);
        addCubeButton_->setCoord(440, 42, 86, 29);
        deleteButton_->setCoord(534, 42, 72, 29);
        resetViewButton_->setCoord(614, 42, 88, 29);

        const int inset = 8;
        // Child positions are relative to editorScreen so the Scene viewport and
        // widgets share SDL's logical window coordinate system.
        const int sideHeight = std::max(1, panelHeight - 45);
        hierarchyTitle_->setCoord(10, kToolbarHeight + 7, std::max(80, leftWidth - 20), 26);
        inspectorTitle_->setCoord(
            width - rightWidth + 10, kToolbarHeight + 7, std::max(80, rightWidth - 20), 26);
        hierarchyList_->setCoord(
            inset, kToolbarHeight + 36, std::max(1, leftWidth - inset * 2), sideHeight);
        selectedTitle_->setCoord(
            width - rightWidth + 10, kToolbarHeight + 36, std::max(1, rightWidth - 20), 28);
        positionTitle_->setCoord(
            width - rightWidth + 10, kToolbarHeight + 78, std::max(1, rightWidth - 20), 24);
        const int propertyWidth = std::max(60, (rightWidth - 28) / 3);
        for (int axis = 0; axis < 3; ++axis) {
            const int x = width - rightWidth + 10 + axis * propertyWidth;
            axisLabels_[axis]->setCoord(x, kToolbarHeight + 106, propertyWidth - 6, 20);
            positionEdits_[axis]->setCoord(
                x, kToolbarHeight + 126, std::max(54, propertyWidth - 8), 30);
        }
        inspectorHint_->setCoord(
            width - rightWidth + 10, kToolbarHeight + 166, std::max(1, rightWidth - 20), 42);
        sceneRect_ = {static_cast<float>(leftWidth),
                      static_cast<float>(kToolbarHeight),
                      static_cast<float>(centreWidth),
                      static_cast<float>(panelHeight)};
        const int hintWidth = std::min(300, centreWidth - 20);
        sceneHint_->setCoord(leftWidth + 10,
                             std::max(kToolbarHeight + 4, height - kFooterHeight - 34),
                             std::max(1, hintWidth),
                             26);
        footerStatus_->setCoord(
            8, height - kFooterHeight + 1, std::max(1, width - 16), kFooterHeight - 2);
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
    }

    void refreshHierarchy() {
        if (!hierarchyList_) {
            return;
        }
        ignoreHierarchyChange_ = true;
        hierarchyList_->removeAllItems();
        hierarchyRows_.clear();
        auto entities = world_.entities();
        std::sort(
            entities.begin(), entities.end(), [](Entity a, Entity b) { return a.index < b.index; });
        for (const Entity entity : entities) {
            if (!world_.has<Transform>(entity) || world_.has<TerrainTreeMember>(entity)) {
                continue;
            }
            const auto* name = world_.tryGet<ObjectName>(entity);
            std::string row;
            unsigned depth = 0;
            for (Entity parent = getParent(world_, entity); parent != Entity{} && depth < 12;
                 parent = getParent(world_, parent)) {
                ++depth;
            }
            row.assign(depth * 2, ' ');
            row += name && !name->value.empty() ? name->value
                                                : "Object " + std::to_string(entity.index);
            hierarchyList_->addItem(MyGUI::UString(row));
            hierarchyRows_.push_back(entity);
            if (entity == selected_) {
                hierarchyList_->setIndexSelected(hierarchyRows_.size() - 1);
            }
        }
        ignoreHierarchyChange_ = false;
        hierarchyDirty_ = false;
    }

    void rebuildHierarchy() {
        refreshHierarchy();
    }

    void refreshInspector(bool force) {
        if (!selectedTitle_) {
            return;
        }
        const bool valid = world_.alive(selected_) && world_.has<Transform>(selected_);
        if (!force && MyGUI::InputManager::getInstance().getKeyFocusWidget()) {
            auto* focus = MyGUI::InputManager::getInstance().getKeyFocusWidget();
            if (focus == positionEdits_[0] || focus == positionEdits_[1] ||
                focus == positionEdits_[2]) {
                return;
            }
        }
        for (auto* edit : positionEdits_) {
            edit->setEnabled(valid);
        }
        deleteButton_->setEnabled(valid);
        if (!valid) {
            selectedTitle_->setCaption("No selection");
            for (auto* edit : positionEdits_) {
                edit->setCaption("");
            }
            return;
        }
        const auto* name = world_.tryGet<ObjectName>(selected_);
        selectedTitle_->setCaption(
            name ? MyGUI::UString(name->value)
                 : MyGUI::UString("Object " + std::to_string(selected_.index)));
        const Transform local = localTransform(world_, selected_);
        const float values[] = {local.position.x, local.position.y, local.position.z};
        for (int axis = 0; axis < 3; ++axis) {
            positionEdits_[axis]->setCaption(numberText(values[axis]));
        }
    }

    static std::string numberText(float value) {
        std::ostringstream text;
        text << std::fixed << std::setprecision(3) << value;
        return text.str();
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
        const auto projectName = currentProject_.empty()
                                     ? std::string("Untitled Project")
                                     : std::filesystem::path(currentProject_).stem().string();
        projectTitle_->setCaption(projectName + (dirty_ ? " *" : ""));
    }

    void setStatus(std::string message) {
        status_ = std::move(message);
        updateStatus();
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
        setStatus("Choose a name and location for the new project.");
        projectDialog_.show(window_, true, {});
    }

    void onOpenProject(MyGUI::Widget*) {
        requestOpenProject();
    }

    void requestOpenProject() {
        if (editorMode_ && projectDirty()) {
            const int decision = askUnsaved("Open another project?");
            if (decision == 0) {
                return;
            }
            if (decision == 1 && !saveProject()) {
                return;
            }
        }
        projectDialog_.show(window_, false, currentProject_);
        setStatus("Waiting for the system project picker.");
    }

    void onOpenRecent(MyGUI::Widget*) {
        if (recentSelection_ >= recent_.paths().size()) {
            setStatus("Select a recent project first.");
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
        if (!result->error.empty()) {
            setStatus(result->error);
            return;
        }
        if (result->path.empty()) {
            return;
        }
        std::string path = result->path;
        try {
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

    bool openProject(const std::string& path, std::string& error) {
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
            levels_ = std::move(stagedLevels);
            levels_->commit(sceneName, false);
            renderer_.setAssetRoot(assets_.root);
            camera_ = stagedCamera;
            reservedSource_ = std::move(stagedSource);
            currentProject_ = path;
            savedProjectState_ = originalState;
            dirty_ = savedProjectState_ != projectContentState(world_, reservedSource_, camera_);
            selected_ = {};
            hierarchySelection.clear();
            hierarchyPrimary = {};
            history_ = std::make_unique<EditorHistory>(world_, selected_);
            hierarchyDirty_ = true;
            refreshLevelList();
            updateWindowTitle();
            error.clear();
            return true;
        } catch (const std::exception& exception) {
            error = exception.what();
            return false;
        }
    }

    bool saveProject() {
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

    void onSaveProject(MyGUI::Widget*) {
        saveProject();
    }

    void onSaveLevel(MyGUI::Widget*) {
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
        if (input.isFocusKey()) {
            return;
        }
        const bool control = (key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        if (control && key.scancode == SDL_SCANCODE_S) {
            saveProject();
        } else if (control && key.scancode == SDL_SCANCODE_O) {
            requestOpenProject();
        } else if (control && key.scancode == SDL_SCANCODE_Z && history_) {
            history_->commit(world_, selected_);
            if (history_->undo(world_, selected_)) {
                syncHierarchySelection(world_, selected_);
                updateHierarchy(world_);
                hierarchyDirty_ = true;
                refreshHierarchy();
                refreshInspector(true);
            }
        } else if (control && key.scancode == SDL_SCANCODE_Y && history_) {
            history_->commit(world_, selected_);
            if (history_->redo(world_, selected_)) {
                syncHierarchySelection(world_, selected_);
                updateHierarchy(world_);
                hierarchyDirty_ = true;
                refreshHierarchy();
                refreshInspector(true);
            }
        } else if (key.scancode == SDL_SCANCODE_DELETE && world_.alive(selected_)) {
            deleteSelected();
        }
    }

    void onAddCube(MyGUI::Widget*) {
        if (!editorMode_ || !levels_) {
            setStatus("Open a project before editing the scene.");
            return;
        }
        history_->commit(world_, selected_);
        Vec3 position = camera_.target;
        position.y += .5f;
        selected_ = addCubeEntity(position);
        syncHierarchySelection(world_, selected_);
        updateHierarchy(world_);
        history_->commit(world_, selected_);
        hierarchyDirty_ = true;
        refreshHierarchy();
        refreshInspector(true);
        setStatus("Created a Cube.");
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

    void onCreateLevel(MyGUI::Widget*) {
        if (!levels_ || !editorMode_) {
            return;
        }
        if (levels_->busy()) {
            setStatus("Wait for the current level transition to finish.");
            return;
        }
        if (projectDirty()) {
            const int decision = askUnsaved("Save the current project before creating a level?");
            if (decision == 0 || (decision == 1 && !saveProject())) {
                return;
            }
        }
        const std::string name = levelNameEdit_->getCaption().asUTF8();
        try {
            levels_->create(name);
            refreshLevelList();
            if (!levels_->load(name)) {
                throw std::runtime_error(levels_->error.empty() ? "Could not load the new level."
                                                                : levels_->error);
            }
            setStatus("Loading level " + name + "...");
        } catch (const std::exception& error) {
            setStatus(error.what());
        }
    }

    void onLevelSelection(MyGUI::ComboBox*, std::size_t index) {
        if (ignoreLevelChange_ || !levels_ || index >= levels_->names().size()) {
            return;
        }
        const std::string name = levels_->names()[index];
        if (name == levels_->current()) {
            return;
        }
        if (levels_->busy()) {
            setStatus("A level transition is already in progress.");
            return;
        }
        if (projectDirty()) {
            const int decision = askUnsaved("Save the current project before switching levels?");
            if (decision == 0 || (decision == 1 && !saveProject())) {
                refreshLevelList();
                return;
            }
        }
        if (!levels_->load(name)) {
            setStatus(levels_->error);
            refreshLevelList();
            return;
        }
        setStatus("Loading level " + name + "...");
    }

    void refreshLevelList() {
        if (!levelCombo_) {
            return;
        }
        ignoreLevelChange_ = true;
        levelCombo_->removeAllItems();
        if (levels_) {
            for (const auto& name : levels_->names()) {
                levelCombo_->addItem(MyGUI::UString(name));
            }
            const auto& current = levels_->current();
            if (!current.empty()) {
                const auto found =
                    std::find(levels_->names().begin(), levels_->names().end(), current);
                if (found != levels_->names().end()) {
                    levelCombo_->setIndexSelected(
                        static_cast<std::size_t>(found - levels_->names().begin()));
                }
            }
        }
        ignoreLevelChange_ = false;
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

    void onHierarchySelection(MyGUI::ListBox*, std::size_t index) {
        if (ignoreHierarchyChange_ || index >= hierarchyRows_.size()) {
            return;
        }
        selected_ = hierarchyRows_[index];
        syncHierarchySelection(world_, selected_);
        refreshInspector(true);
    }

    void onPositionAccept(MyGUI::EditBox* edit) {
        if (!world_.alive(selected_) || !world_.has<Transform>(selected_)) {
            return;
        }
        int axis = -1;
        for (int i = 0; i < 3; ++i) {
            if (positionEdits_[i] == edit) {
                axis = i;
            }
        }
        if (axis < 0) {
            return;
        }
        const std::string text = edit->getCaption().asUTF8();
        char* end = nullptr;
        const float value = std::strtof(text.c_str(), &end);
        while (end && *end && std::isspace(static_cast<unsigned char>(*end))) {
            ++end;
        }
        if (end == text.c_str() || (end && *end) || !std::isfinite(value) ||
            std::abs(value) > 1000000.0f) {
            setStatus("Enter a finite position value between -1,000,000 and 1,000,000.");
            refreshInspector(true);
            return;
        }
        Transform local = localTransform(world_, selected_);
        if (axis == 0) {
            local.position.x = value;
        } else if (axis == 1) {
            local.position.y = value;
        } else {
            local.position.z = value;
        }
        history_->commit(world_, selected_);
        setLocalTransform(world_, selected_, local);
        updateHierarchy(world_);
        history_->commit(world_, selected_);
        refreshInspector(true);
        setStatus("Updated local position. Undo is available with Ctrl+Z.");
    }

    void handleMouseDown(const SDL_MouseButtonEvent& event) {
        if (!editorMode_ || !sceneRect_.contains(event.x, event.y)) {
            return;
        }
        if (event.button == SDL_BUTTON_LEFT) {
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
        if (!editorMode_) {
            return;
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
        if (!editorMode_ || !sceneRect_.contains(event.mouse_x, event.mouse_y)) {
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
        renderer_.draw(
            world_, viewProjection, width, height, camera_.position(), left, bottom, true);
        renderer_.drawEditorGrid(gridSettings_, viewProjection);
        if (world_.alive(selected_)) {
            const auto* transform = world_.tryGet<Transform>(selected_);
            const auto* collider = world_.tryGet<Collider>(selected_);
            if (transform && collider) {
                renderer_.drawCollider(*transform, *collider, viewProjection, .8f);
            }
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
