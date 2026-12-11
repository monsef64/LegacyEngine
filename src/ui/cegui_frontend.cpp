#include "cegui_frontend.hpp"

#include <CEGUI/CEGUI.h>
#include <CEGUI/DefaultLogger.h>
#include <CEGUI/FontManager.h>
#include <CEGUI/RendererModules/OpenGL/GL3Renderer.h>
#include <CEGUI/GUIContext.h>
#include <CEGUI/DefaultResourceProvider.h>
#include <CEGUI/ImageManager.h>
#include <CEGUI/MouseCursor.h>
#include <CEGUI/falagard/WidgetLookManager.h>
#include <CEGUI/Window.h>
#include <CEGUI/WindowManager.h>
#include <CEGUI/widgets/FrameWindow.h>
#include <CEGUI/widgets/MenuItem.h>
#include <CEGUI/widgets/Menubar.h>
#include <CEGUI/widgets/PopupMenu.h>
#include <CEGUI/widgets/PushButton.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using Action = CeguiFrontend::Action;
using Command = CeguiFrontend::Command;
using MenuEntry = std::pair<std::string, Command>;
constexpr const char* kResourceGroup = "LegacyEngine";

Command command(Action action, int value = 0) { return {action, value}; }

bool isMouseEvent(Uint32 type) {
    return type == SDL_EVENT_MOUSE_MOTION || type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
           type == SDL_EVENT_MOUSE_BUTTON_UP || type == SDL_EVENT_MOUSE_WHEEL;
}

bool isKeyboardEvent(Uint32 type) {
    return type == SDL_EVENT_KEY_DOWN || type == SDL_EVENT_KEY_UP ||
           type == SDL_EVENT_TEXT_INPUT || type == SDL_EVENT_TEXT_EDITING;
}

CEGUI::MouseButton convertMouseButton(Uint8 button) {
    switch (button) {
    case SDL_BUTTON_LEFT: return CEGUI::LeftButton;
    case SDL_BUTTON_MIDDLE: return CEGUI::MiddleButton;
    case SDL_BUTTON_RIGHT: return CEGUI::RightButton;
    case SDL_BUTTON_X1: return CEGUI::X1Button;
    case SDL_BUTTON_X2: return CEGUI::X2Button;
    default: return CEGUI::NoButton;
    }
}

CEGUI::Key::Scan convertKey(SDL_Scancode key) {
    switch (key) {
    case SDL_SCANCODE_A: return CEGUI::Key::A;
    case SDL_SCANCODE_B: return CEGUI::Key::B;
    case SDL_SCANCODE_C: return CEGUI::Key::C;
    case SDL_SCANCODE_D: return CEGUI::Key::D;
    case SDL_SCANCODE_E: return CEGUI::Key::E;
    case SDL_SCANCODE_F: return CEGUI::Key::F;
    case SDL_SCANCODE_G: return CEGUI::Key::G;
    case SDL_SCANCODE_H: return CEGUI::Key::H;
    case SDL_SCANCODE_I: return CEGUI::Key::I;
    case SDL_SCANCODE_J: return CEGUI::Key::J;
    case SDL_SCANCODE_K: return CEGUI::Key::K;
    case SDL_SCANCODE_L: return CEGUI::Key::L;
    case SDL_SCANCODE_M: return CEGUI::Key::M;
    case SDL_SCANCODE_N: return CEGUI::Key::N;
    case SDL_SCANCODE_O: return CEGUI::Key::O;
    case SDL_SCANCODE_P: return CEGUI::Key::P;
    case SDL_SCANCODE_Q: return CEGUI::Key::Q;
    case SDL_SCANCODE_R: return CEGUI::Key::R;
    case SDL_SCANCODE_S: return CEGUI::Key::S;
    case SDL_SCANCODE_T: return CEGUI::Key::T;
    case SDL_SCANCODE_U: return CEGUI::Key::U;
    case SDL_SCANCODE_V: return CEGUI::Key::V;
    case SDL_SCANCODE_W: return CEGUI::Key::W;
    case SDL_SCANCODE_X: return CEGUI::Key::X;
    case SDL_SCANCODE_Y: return CEGUI::Key::Y;
    case SDL_SCANCODE_Z: return CEGUI::Key::Z;
    case SDL_SCANCODE_0: return CEGUI::Key::Zero;
    case SDL_SCANCODE_1: return CEGUI::Key::One;
    case SDL_SCANCODE_2: return CEGUI::Key::Two;
    case SDL_SCANCODE_3: return CEGUI::Key::Three;
    case SDL_SCANCODE_4: return CEGUI::Key::Four;
    case SDL_SCANCODE_5: return CEGUI::Key::Five;
    case SDL_SCANCODE_6: return CEGUI::Key::Six;
    case SDL_SCANCODE_7: return CEGUI::Key::Seven;
    case SDL_SCANCODE_8: return CEGUI::Key::Eight;
    case SDL_SCANCODE_9: return CEGUI::Key::Nine;
    case SDL_SCANCODE_ESCAPE: return CEGUI::Key::Escape;
    case SDL_SCANCODE_RETURN: return CEGUI::Key::Return;
    case SDL_SCANCODE_KP_ENTER: return CEGUI::Key::NumpadEnter;
    case SDL_SCANCODE_BACKSPACE: return CEGUI::Key::Backspace;
    case SDL_SCANCODE_TAB: return CEGUI::Key::Tab;
    case SDL_SCANCODE_SPACE: return CEGUI::Key::Space;
    case SDL_SCANCODE_DELETE: return CEGUI::Key::Delete;
    case SDL_SCANCODE_INSERT: return CEGUI::Key::Insert;
    case SDL_SCANCODE_HOME: return CEGUI::Key::Home;
    case SDL_SCANCODE_END: return CEGUI::Key::End;
    case SDL_SCANCODE_PAGEUP: return CEGUI::Key::PageUp;
    case SDL_SCANCODE_PAGEDOWN: return CEGUI::Key::PageDown;
    case SDL_SCANCODE_LEFT: return CEGUI::Key::ArrowLeft;
    case SDL_SCANCODE_RIGHT: return CEGUI::Key::ArrowRight;
    case SDL_SCANCODE_UP: return CEGUI::Key::ArrowUp;
    case SDL_SCANCODE_DOWN: return CEGUI::Key::ArrowDown;
    case SDL_SCANCODE_LSHIFT: return CEGUI::Key::LeftShift;
    case SDL_SCANCODE_RSHIFT: return CEGUI::Key::RightShift;
    case SDL_SCANCODE_LCTRL: return CEGUI::Key::LeftControl;
    case SDL_SCANCODE_RCTRL: return CEGUI::Key::RightControl;
    case SDL_SCANCODE_LALT: return CEGUI::Key::LeftAlt;
    case SDL_SCANCODE_RALT: return CEGUI::Key::RightAlt;
    case SDL_SCANCODE_F1: return CEGUI::Key::F1;
    case SDL_SCANCODE_F2: return CEGUI::Key::F2;
    case SDL_SCANCODE_F3: return CEGUI::Key::F3;
    case SDL_SCANCODE_F4: return CEGUI::Key::F4;
    case SDL_SCANCODE_F5: return CEGUI::Key::F5;
    case SDL_SCANCODE_F6: return CEGUI::Key::F6;
    case SDL_SCANCODE_F7: return CEGUI::Key::F7;
    case SDL_SCANCODE_F8: return CEGUI::Key::F8;
    case SDL_SCANCODE_F9: return CEGUI::Key::F9;
    case SDL_SCANCODE_F10: return CEGUI::Key::F10;
    case SDL_SCANCODE_F11: return CEGUI::Key::F11;
    case SDL_SCANCODE_F12: return CEGUI::Key::F12;
    case SDL_SCANCODE_MINUS: return CEGUI::Key::Minus;
    case SDL_SCANCODE_EQUALS: return CEGUI::Key::Equals;
    case SDL_SCANCODE_LEFTBRACKET: return CEGUI::Key::LeftBracket;
    case SDL_SCANCODE_RIGHTBRACKET: return CEGUI::Key::RightBracket;
    case SDL_SCANCODE_BACKSLASH: return CEGUI::Key::Backslash;
    case SDL_SCANCODE_SEMICOLON: return CEGUI::Key::Semicolon;
    case SDL_SCANCODE_APOSTROPHE: return CEGUI::Key::Apostrophe;
    case SDL_SCANCODE_GRAVE: return CEGUI::Key::Grave;
    case SDL_SCANCODE_COMMA: return CEGUI::Key::Comma;
    case SDL_SCANCODE_PERIOD: return CEGUI::Key::Period;
    case SDL_SCANCODE_SLASH: return CEGUI::Key::Slash;
    default: return CEGUI::Key::Unknown;
    }
}

void injectUtf8(CEGUI::GUIContext& context, const char* text) {
    const auto* cursor = reinterpret_cast<const unsigned char*>(text);
    while (*cursor) {
        CEGUI::utf32 codepoint = 0;
        size_t trailing = 0;
        if (*cursor < 0x80) {
            codepoint = *cursor++;
        } else if ((*cursor & 0xE0) == 0xC0) {
            codepoint = *cursor++ & 0x1F;
            trailing = 1;
        } else if ((*cursor & 0xF0) == 0xE0) {
            codepoint = *cursor++ & 0x0F;
            trailing = 2;
        } else if ((*cursor & 0xF8) == 0xF0) {
            codepoint = *cursor++ & 0x07;
            trailing = 3;
        } else {
            ++cursor;
            continue;
        }
        for (size_t i = 0; i < trailing && *cursor; ++i, ++cursor)
            codepoint = (codepoint << 6) | (*cursor & 0x3F);
        context.injectChar(codepoint);
    }
}

} // namespace

struct CeguiFrontend::Impl {
    std::vector<Command> actions;
    std::vector<std::string> recentPaths;
    std::string error;
    std::filesystem::path resourceRoot;
    CEGUI::DefaultLogger* logger{};
    CEGUI::OpenGL3Renderer* renderer{};
    CEGUI::GUIContext* context{};
    CEGUI::Window* root{};
    CEGUI::Menubar* menuBar{};
    CEGUI::PopupMenu* recentPopup{};
    CEGUI::MenuItem* playMenuItem{};
    CEGUI::MenuItem* pauseMenuItem{};
    CEGUI::MenuItem* stopMenuItem{};
    CEGUI::MenuItem* separateGameMenuItem{};
    CEGUI::MenuItem* fullscreenGameMenuItem{};
    CEGUI::Window* toolbar{};
    std::array<CEGUI::PushButton*, 8> toolbarButtons{};
    std::array<bool, 8> toolbarButtonsFromLayout{};
    bool isActive{};
    bool ready{};
    bool bootstrapped{};
    bool menuBarFromLayout{};
    bool toolbarFromLayout{};
    int lastWidth{};
    int lastHeight{};
    float layoutScale{1.0f};

    CEGUI::Window* create(const char* type, const std::string& name) {
        return CEGUI::WindowManager::getSingleton().createWindow(type, name);
    }

    CEGUI::PushButton* button(CEGUI::Window* parent,
                              const std::string& name,
                              const std::string& text,
                              const CEGUI::UDim& x,
                              const CEGUI::UDim& y,
                              const CEGUI::UDim& width,
                              const CEGUI::UDim& height,
                              Command callbackCommand,
                              CEGUI::Window* existing = nullptr) {
        auto* result = existing ? dynamic_cast<CEGUI::PushButton*>(existing)
                                : static_cast<CEGUI::PushButton*>(create("TaharezLook/Button", name));
        if (!result)
            throw std::runtime_error("CEGUI layout toolbar controls must be TaharezLook/Buttons");
        result->setText(text);
        if (!existing) {
            result->setPosition({x, y});
            result->setSize({width, height});
            parent->addChild(result);
        }
        result->subscribeEvent(CEGUI::PushButton::EventClicked,
                               CEGUI::Event::Subscriber([this, callbackCommand](const CEGUI::EventArgs&) {
                                   actions.push_back(callbackCommand);
                                   return true;
                               }));
        return result;
    }

    void rebuildRecentMenu() {
        if (!recentPopup)
            return;
        while (recentPopup->getChildCount() > 0)
            CEGUI::WindowManager::getSingleton().destroyWindow(recentPopup->getChildAtIdx(0));

        if (recentPaths.empty()) {
            auto* item = static_cast<CEGUI::MenuItem*>(create("TaharezLook/MenuItem", "menu.file.recent.none"));
            item->setText("No recent projects");
            item->setEnabled(false);
            recentPopup->addChild(item);
            return;
        }
        for (size_t index = 0; index < recentPaths.size(); ++index) {
            auto* item = static_cast<CEGUI::MenuItem*>(
                create("TaharezLook/MenuItem", "menu.file.recent." + std::to_string(index)));
            item->setText(recentPaths[index]);
            item->subscribeEvent(CEGUI::MenuItem::EventClicked,
                                 CEGUI::Event::Subscriber([this, index](const CEGUI::EventArgs&) {
                                     actions.push_back(command(Action::OpenRecentProject,
                                                               static_cast<int>(index)));
                                     return true;
                                 }));
            recentPopup->addChild(item);
        }
    }

    void addMenu(const std::string& caption, const std::vector<MenuEntry>& entries) {
        auto* popup = static_cast<CEGUI::PopupMenu*>(
            create("TaharezLook/PopupMenu", "popup." + caption));
        for (size_t index = 0; index < entries.size(); ++index) {
            auto* item = static_cast<CEGUI::MenuItem*>(create(
                "TaharezLook/MenuItem", "menu." + caption + "." + std::to_string(index)));
            item->setText(entries[index].first);
            item->subscribeEvent(CEGUI::MenuItem::EventClicked,
                                 CEGUI::Event::Subscriber([this, callbackCommand = entries[index].second](
                                                              const CEGUI::EventArgs&) {
                                     actions.push_back(callbackCommand);
                                     return true;
                                 }));
            if (caption == "Play") {
                switch (entries[index].second.action) {
                case Action::Play: playMenuItem = item; break;
                case Action::Pause: pauseMenuItem = item; break;
                case Action::Stop: stopMenuItem = item; break;
                case Action::ToggleSeparateGame: separateGameMenuItem = item; break;
                case Action::ToggleGameFullscreen: fullscreenGameMenuItem = item; break;
                default: break;
                }
            }
            popup->addChild(item);
        }
        if (caption == "File") {
            auto* recentItem = static_cast<CEGUI::MenuItem*>(
                create("TaharezLook/MenuItem", "menu.file.open-recent"));
            recentItem->setText("Open Recent");
            recentPopup = static_cast<CEGUI::PopupMenu*>(
                create("TaharezLook/PopupMenu", "popup.file.recent"));
            recentItem->setPopupMenu(recentPopup);
            popup->addChild(recentItem);
            rebuildRecentMenu();
        }
        auto* top = static_cast<CEGUI::MenuItem*>(create("TaharezLook/MenuItem", "top." + caption));
        top->setText(caption);
        top->setPopupMenu(popup);
        menuBar->addChild(top);
    }

    void createMenus() {
        menuBarFromLayout = root->isChild("main.menubar");
        if (menuBarFromLayout) {
            menuBar = dynamic_cast<CEGUI::Menubar*>(root->getChild("main.menubar"));
            if (!menuBar)
                throw std::runtime_error("CEGUI layout main.menubar must be a TaharezLook/Menubar");
        } else {
            menuBar = static_cast<CEGUI::Menubar*>(create("TaharezLook/Menubar", "main.menubar"));
            menuBar->setPosition({CEGUI::UDim(0, 0), CEGUI::UDim(0, 0)});
            menuBar->setSize({CEGUI::UDim(1, 0), CEGUI::UDim(0, 28)});
            root->addChild(menuBar);
        }

        addMenu("File", {
            {"Open Project...", command(Action::OpenProject)},
            {"Save Project", command(Action::SaveProject)},
            {"Save Project As...", command(Action::SaveProjectAs)},
            {"New Level...", command(Action::NewLevel)},
            {"Save Level", command(Action::SaveLevel)},
            {"Export Game...", command(Action::ExportGame)},
            {"Quit", command(Action::Quit)},
        });
        addMenu("Edit", {
            {"Undo", command(Action::Undo)}, {"Redo", command(Action::Redo)},
            {"Duplicate", command(Action::Duplicate)}, {"Copy", command(Action::Copy)},
            {"Paste", command(Action::Paste)}, {"Parent / Unparent", command(Action::Parent)},
        });
        addMenu("Create", {
            {"Audio Source", command(Action::CreateObject, 6)},
            {"Camera", command(Action::CreateObject, 5)},
            {"FPS Controller", command(Action::CreateObject, 13)},
            {"Third-Person Controller", command(Action::CreateObject, 24)},
            {"Character Controller", command(Action::CreateObject, 12)},
            {"Empty GameObject", command(Action::CreateObject, 0)},
            {"Clouds", command(Action::CreateObject, 19)},
            {"Fog", command(Action::CreateObject, 20)},
            {"River", command(Action::CreateObject, 21)},
            {"Skybox", command(Action::CreateObject, 11)},
            {"Terrain", command(Action::CreateObject, 18)},
            {"Water", command(Action::CreateObject, 23)},
            {"Laser", command(Action::CreateObject, 16)},
            {"Directional Light", command(Action::CreateObject, 7)},
            {"Point Light", command(Action::CreateObject, 8)},
            {"Spot Light", command(Action::CreateObject, 9)},
            {"Light Shafts", command(Action::CreateObject, 17)},
            {"Particles", command(Action::CreateObject, 15)},
            {"Raycast", command(Action::CreateObject, 14)},
            {"Capsule", command(Action::CreateObject, 1)},
            {"Cone", command(Action::CreateObject, 2)},
            {"Cube", command(Action::CreateObject, 3)},
            {"Plane", command(Action::CreateObject, 10)},
            {"Sphere", command(Action::CreateObject, 4)},
            {"Vehicle", command(Action::CreateObject, 22)},
        });
        addMenu("View", {
            {"Hierarchy", command(Action::ToggleMainPanel, 0)},
            {"Inspector", command(Action::ToggleMainPanel, 1)},
            {"Scene", command(Action::ToggleMainPanel, 2)},
            {"Script Editor Panel", command(Action::ToggleMainPanel, 3)},
            {"Console", command(Action::ToggleMainPanel, 4)},
            {"Assets", command(Action::ToggleMainPanel, 5)},
            {"Game", command(Action::ToggleMainPanel, 6)},
            {"Animation", command(Action::ToggleAnimation)},
            {"Animator", command(Action::ToggleAnimator)},
            {"Lighting", command(Action::ToggleLighting)},
            {"Occlusion Culling", command(Action::ToggleOcclusion)},
            {"Navigation", command(Action::ToggleNavigation)},
            {"Reset Layout", command(Action::ResetLayout)},
        });
        addMenu("Play", {
            {"Play (F5)", command(Action::Play)},
            {"Pause (F6)", command(Action::Pause)},
            {"Stop (F7)", command(Action::Stop)},
            {"Toggle Separate Game Window", command(Action::ToggleSeparateGame)},
            {"Toggle Fullscreen Game Window", command(Action::ToggleGameFullscreen)},
        });
        addMenu("Project", {
            {"Backup", command(Action::BackupProject)},
            {"Fix Project", command(Action::FixProject)},
            {"Input Settings", command(Action::InputSettings)},
            {"Tags", command(Action::Tags)},
            {"Layers", command(Action::Layers)},
            {"Discord RPC", command(Action::DiscordSettings)},
            {"Rendering Settings", command(Action::RenderingSettings)},
        });
        addMenu("Settings", {
            {"Script Editor", command(Action::ScriptEditor)},
            {"Editor Settings", command(Action::EditorSettings)},
        });
        addMenu("Debug", {
            {"Show FPS", command(Action::ShowFPS)},
            {"Profiler", command(Action::ShowProfiler)},
            {"Show Game Colliders", command(Action::ShowGameColliders)},
        });
        addMenu("Help", {
            {"Documentation", command(Action::Documentation)},
            {"Luau Script Reference", command(Action::ScriptReference)},
            {"GitHub", command(Action::GitHub)},
            {"About", command(Action::About)},
        });
        addMenu("Frontend", {{"Return to ImGui", command(Action::ReturnToImGui)}});
    }

    void createToolbar() {
        toolbarFromLayout = root->isChild("main.toolbar");
        if (toolbarFromLayout) {
            toolbar = root->getChild("main.toolbar");
        } else {
            toolbar = create("TaharezLook/StaticText", "main.toolbar");
            toolbar->setText("");
            toolbar->setProperty("FrameEnabled", "True");
            toolbar->setProperty("BackgroundEnabled", "True");
            toolbar->setPosition({CEGUI::UDim(0, 8), CEGUI::UDim(0, 31)});
            toolbar->setSize({CEGUI::UDim(1, -16), CEGUI::UDim(0, 42)});
            root->addChild(toolbar);
        }
        const std::array<float, 8> x{{2, 88, 180, 260, 328, 396, 512, -94}};
        const std::array<float, 8> widths{{82, 88, 76, 64, 64, 112, 105, 88}};
        const std::array<const char*, 8> names{{
            "toolbar.play", "toolbar.pause", "toolbar.stop", "toolbar.undo", "toolbar.redo",
            "toolbar.separate-game", "toolbar.fullscreen", "toolbar.return-imgui"}};
        const std::array<const char*, 8> labels{{
            "Play F5", "Pause F6", "Stop F7", "Undo", "Redo", "Separate: Off", "Fullscreen", "ImGui"}};
        const std::array<Action, 8> actions{{
            Action::Play, Action::Pause, Action::Stop, Action::Undo, Action::Redo,
            Action::ToggleSeparateGame, Action::ToggleGameFullscreen, Action::ReturnToImGui}};
        for (size_t i = 0; i < names.size(); ++i) {
            CEGUI::Window* existing = toolbar->isChild(names[i]) ? toolbar->getChild(names[i]) : nullptr;
            toolbarButtonsFromLayout[i] = existing != nullptr;
            const bool trailing = i == names.size() - 1;
            toolbarButtons[i] = button(toolbar, names[i], labels[i],
                                       CEGUI::UDim(trailing ? 1.0f : 0.0f, trailing ? -94.0f : x[i]),
                                       CEGUI::UDim(0, 3), CEGUI::UDim(0, widths[i]),
                                       CEGUI::UDim(0, 34), command(actions[i]), existing);
        }
        toolbarButtons[6]->setVisible(false);
    }

    void initialize(SDL_Window* window) {
        if (ready)
            return;
        if (!window)
            throw std::runtime_error("CEGUI requires a valid SDL window");
        const char* base = SDL_GetBasePath();
        if (base && base[0]) {
            resourceRoot = std::filesystem::path(base) / "data/cegui";
            if (!std::filesystem::exists(resourceRoot))
                resourceRoot = std::filesystem::current_path() / "data/cegui";
        } else {
            resourceRoot = std::filesystem::current_path() / "data/cegui";
        }
        if (!std::filesystem::exists(resourceRoot))
            throw std::runtime_error("CEGUI resources not found at " + resourceRoot.string());

        logger = new CEGUI::DefaultLogger();
        logger->setLoggingLevel(CEGUI::Errors);
        renderer = &CEGUI::OpenGL3Renderer::bootstrapSystem();
        bootstrapped = true;

        auto& provider = *static_cast<CEGUI::DefaultResourceProvider*>(
            CEGUI::System::getSingleton().getResourceProvider());
        provider.setResourceGroupDirectory(kResourceGroup, resourceRoot.string() + "/");
        for (const auto* group : {"imagesets", "fonts", "layouts", "looknfeel", "lua_scripts", "schemes", "schemas"})
            provider.setResourceGroupDirectory(group, (resourceRoot / group).string() + "/");
        CEGUI::ImageManager::setImagesetDefaultResourceGroup("imagesets");
        CEGUI::Font::setDefaultResourceGroup("fonts");
        CEGUI::Scheme::setDefaultResourceGroup("schemes");
        CEGUI::WidgetLookManager::setDefaultResourceGroup("looknfeel");
        CEGUI::WindowManager::setDefaultResourceGroup("layouts");
        CEGUI::SchemeManager::getSingleton().createFromFile("LegacyEngine.scheme", "schemes");
        CEGUI::FontManager::getSingleton().createFromFile("LegacyEngineFont.font", "fonts");
        context = &CEGUI::System::getSingleton().getDefaultGUIContext();
        context->setDefaultFont("LegacyEngineFont");
        context->getMouseCursor().setDefaultImage("TaharezLook/MouseArrow");
        context->getMouseCursor().setVisible(false); // SDL owns the hardware cursor.

        std::string layoutFile = "LegacyEngine.layout";
        std::string layoutGroup = "layouts";
        if (const char* requestedLayout = std::getenv("LEGACYENGINE_CEGUI_LAYOUT");
            requestedLayout && requestedLayout[0]) {
            std::filesystem::path layoutPath(requestedLayout);
            if (layoutPath.is_relative())
                layoutPath = resourceRoot / "layouts" / layoutPath;
            if (!std::filesystem::is_regular_file(layoutPath))
                throw std::runtime_error("CEGUI layout not found: " + layoutPath.string());
            provider.setResourceGroupDirectory("customLayouts",
                                               layoutPath.parent_path().string() + "/");
            layoutFile = layoutPath.filename().string();
            layoutGroup = "customLayouts";
        }
        root = CEGUI::WindowManager::getSingleton().loadLayoutFromFile(layoutFile, layoutGroup);
        if (!root)
            throw std::runtime_error("CEGUI layout failed to create its root window");
        context->setRootWindow(root);
        createMenus();
        createToolbar();
        int width = 1280;
        int height = 720;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        resize(width, height);
        ready = true;
    }

    void resize(int width, int height) {
        if (!renderer || width <= 0 || height <= 0 || (width == lastWidth && height == lastHeight))
            return;
        lastWidth = width;
        lastHeight = height;
        renderer->setDisplaySize(CEGUI::Sizef(static_cast<float>(width), static_cast<float>(height)));
        layoutScale = std::max(0.5f, static_cast<float>(height) / 720.0f);
        if (!menuBarFromLayout && menuBar)
            menuBar->setSize({CEGUI::UDim(1, 0), CEGUI::UDim(0, 28.0f * layoutScale)});
        if (toolbar) {
            if (!toolbarFromLayout) {
                toolbar->setPosition({CEGUI::UDim(0, 8.0f * layoutScale), CEGUI::UDim(0, 31.0f * layoutScale)});
                toolbar->setSize({CEGUI::UDim(1, -16.0f * layoutScale), CEGUI::UDim(0, 42.0f * layoutScale)});
            }
            const std::array<float, 8> x{{2, 88, 180, 260, 328, 396, 512, -94}};
            const std::array<float, 8> w{{82, 88, 76, 64, 64, 112, 105, 88}};
            for (size_t i = 0; i < toolbarButtons.size(); ++i) {
                if (toolbarButtonsFromLayout[i])
                    continue;
                const bool trailing = i == toolbarButtons.size() - 1;
                toolbarButtons[i]->setPosition({CEGUI::UDim(trailing ? 1.0f : 0.0f, x[i] * layoutScale),
                                                CEGUI::UDim(0, 3.0f * layoutScale)});
                toolbarButtons[i]->setSize({CEGUI::UDim(0, w[i] * layoutScale),
                                            CEGUI::UDim(0, 34.0f * layoutScale)});
            }
        }
    }
};

CeguiFrontend::CeguiFrontend() : m_impl(std::make_unique<Impl>()) {}
CeguiFrontend::~CeguiFrontend() { shutdown(); }

bool CeguiFrontend::setActive(bool active, SDL_Window* window) {
    if (!active) {
        m_impl->isActive = false;
        return true;
    }
    try {
        m_impl->initialize(window);
        m_impl->isActive = true;
        return true;
    } catch (const std::exception& exception) {
        const std::string failure = exception.what();
        shutdown(); // Roll back a partially bootstrapped CEGUI system; allow retry/fallback.
        m_impl->error = failure;
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "CEGUI frontend initialization failed: %s",
                     m_impl->error.c_str());
        m_impl->isActive = false;
        return false;
    }
}

bool CeguiFrontend::active() const { return m_impl->isActive; }
bool CeguiFrontend::initialized() const { return m_impl->ready; }
const std::string& CeguiFrontend::error() const { return m_impl->error; }

CeguiFrontend::HeaderMetrics CeguiFrontend::headerMetrics(float logicalWindowHeight) const {
    if (!m_impl->ready || m_impl->lastHeight <= 0) {
        const float scale = std::max(0.5f, logicalWindowHeight / 720.0f);
        return {31.0f * scale, 73.0f * scale};
    }
    const float logicalPerPixel = logicalWindowHeight / static_cast<float>(m_impl->lastHeight);
    float menuBottom = 0.0f;
    float toolbarTop = 0.0f;
    float toolbarBottom = 0.0f;
    if (m_impl->menuBar) {
        const auto position = m_impl->menuBar->getPixelPosition();
        const auto size = m_impl->menuBar->getPixelSize();
        menuBottom = position.d_y + size.d_height;
    }
    if (m_impl->toolbar) {
        const auto position = m_impl->toolbar->getPixelPosition();
        const auto size = m_impl->toolbar->getPixelSize();
        toolbarTop = position.d_y;
        toolbarBottom = position.d_y + size.d_height;
    }
    const float logicalHeight = std::max(0.0f, logicalWindowHeight);
    return {std::clamp(toolbarTop * logicalPerPixel, 0.0f, logicalHeight),
            std::clamp(std::max(menuBottom, toolbarBottom) * logicalPerPixel,
                       0.0f,
                       logicalHeight)};
}

void CeguiFrontend::setRecentProjects(const std::vector<std::string>& paths) {
    if (m_impl->recentPaths == paths)
        return;
    m_impl->recentPaths = paths;
    m_impl->rebuildRecentMenu();
}

void CeguiFrontend::setPlaybackState(bool playing,
                                     bool paused,
                                     bool separateGame,
                                     bool hasGameWindow,
                                     bool gameFullscreen) {
    if (!m_impl->ready)
        return;
    m_impl->toolbarButtons[0]->setText(playing ? "Playing" : "Play F5");
    m_impl->toolbarButtons[0]->setEnabled(!playing);
    m_impl->toolbarButtons[1]->setText(paused ? "Resume F6" : "Pause F6");
    m_impl->toolbarButtons[1]->setEnabled(playing);
    m_impl->toolbarButtons[2]->setEnabled(playing);
    m_impl->toolbarButtons[5]->setText(separateGame ? "Separate: On" : "Separate: Off");
    m_impl->toolbarButtons[5]->setEnabled(!playing);
    m_impl->toolbarButtons[6]->setVisible(hasGameWindow);
    m_impl->toolbarButtons[6]->setText(gameFullscreen ? "Windowed" : "Fullscreen");
    if (m_impl->playMenuItem)
        m_impl->playMenuItem->setEnabled(!playing);
    if (m_impl->pauseMenuItem) {
        m_impl->pauseMenuItem->setText(paused ? "Resume (F6)" : "Pause (F6)");
        m_impl->pauseMenuItem->setEnabled(playing);
    }
    if (m_impl->stopMenuItem)
        m_impl->stopMenuItem->setEnabled(playing);
    if (m_impl->separateGameMenuItem)
        m_impl->separateGameMenuItem->setEnabled(!playing);
    if (m_impl->fullscreenGameMenuItem) {
        m_impl->fullscreenGameMenuItem->setText(gameFullscreen ? "Windowed Game Window" :
                                                                  "Fullscreen Game Window");
        m_impl->fullscreenGameMenuItem->setEnabled(hasGameWindow);
    }
}

bool CeguiFrontend::processEvent(const SDL_Event& event, SDL_Window* window) {
    if (!m_impl->isActive || !m_impl->context || !window)
        return false;
    auto& context = *m_impl->context;
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const Uint32 windowID = event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.windowID
                                : event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP
                                    ? event.button.windowID : 0;
        if (windowID && windowID != SDL_GetWindowID(window))
            return false;
        float x = event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.x : event.button.x;
        float y = event.type == SDL_EVENT_MOUSE_MOTION ? event.motion.y : event.button.y;
        int logicalWidth = 1;
        int logicalHeight = 1;
        SDL_GetWindowSize(window, &logicalWidth, &logicalHeight);
        const int pixelWidth = std::max(1, m_impl->lastWidth);
        const int pixelHeight = std::max(1, m_impl->lastHeight);
        const float pixelX = x * static_cast<float>(pixelWidth) / static_cast<float>(std::max(1, logicalWidth));
        const float pixelY = y * static_cast<float>(pixelHeight) / static_cast<float>(std::max(1, logicalHeight));
        context.injectMousePosition(pixelX, pixelY);
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            const auto button = convertMouseButton(event.button.button);
            if (button != CEGUI::NoButton)
                context.injectMouseButtonDown(button);
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            const auto button = convertMouseButton(event.button.button);
            if (button != CEGUI::NoButton)
                context.injectMouseButtonUp(button);
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        if (event.wheel.windowID && event.wheel.windowID != SDL_GetWindowID(window))
            return false;
        int logicalWidth = 1;
        int logicalHeight = 1;
        SDL_GetWindowSize(window, &logicalWidth, &logicalHeight);
        context.injectMousePosition(
            event.wheel.mouse_x * static_cast<float>(std::max(1, m_impl->lastWidth)) /
                static_cast<float>(std::max(1, logicalWidth)),
            event.wheel.mouse_y * static_cast<float>(std::max(1, m_impl->lastHeight)) /
                static_cast<float>(std::max(1, logicalHeight)));
        context.injectMouseWheelChange(event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED
                                           ? -event.wheel.y : event.wheel.y);
        break;
    }
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        if (event.key.windowID && event.key.windowID != SDL_GetWindowID(window))
            return false;
        const auto key = convertKey(event.key.scancode);
        if (key != CEGUI::Key::Unknown) {
            if (event.type == SDL_EVENT_KEY_DOWN)
                context.injectKeyDown(key);
            else
                context.injectKeyUp(key);
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (event.text.windowID && event.text.windowID != SDL_GetWindowID(window))
            return false;
        injectUtf8(context, event.text.text);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        if (event.window.windowID == SDL_GetWindowID(window))
            m_impl->resize(event.window.data1, event.window.data2);
        return false; // keep SDL/ImGui window bookkeeping intact
    default:
        break;
    }
    const auto* pointerTarget = context.getWindowContainingMouse();
    if (isMouseEvent(event.type))
        return pointerTarget && pointerTarget != m_impl->root;
    // CEGUI contributes menus and buttons, not text-entry widgets. Keep the
    // editor's focused text controls and global keyboard shortcuts on SDL/ImGui.
    if (isKeyboardEvent(event.type))
        return false;
    return false;
}

void CeguiFrontend::update(float deltaSeconds, int pixelWidth, int pixelHeight) {
    if (!m_impl->isActive || !m_impl->context)
        return;
    m_impl->resize(pixelWidth, pixelHeight);
    m_impl->context->injectTimePulse(std::clamp(deltaSeconds, 0.0f, 0.1f));
}

void CeguiFrontend::render() {
    if (!m_impl->isActive || !m_impl->ready)
        return;
    CEGUI::System::getSingleton().renderAllGUIContexts();
}

std::vector<CeguiFrontend::Command> CeguiFrontend::takeActions() {
    std::vector<Command> result;
    result.swap(m_impl->actions);
    return result;
}

void CeguiFrontend::shutdown() {
    if (!m_impl)
        return;
    if (m_impl->bootstrapped) {
        try {
            CEGUI::OpenGL3Renderer::destroySystem();
        } catch (const std::exception& exception) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Error shutting down CEGUI: %s", exception.what());
        }
    }
    // bootstrapSystem can throw before it returns (for example, if the active
    // GL context is unsupported). Keep ownership of the logger so rollback also
    // releases this pre-bootstrap allocation and a later retry can start clean.
    delete m_impl->logger;
    m_impl->logger = nullptr;
    m_impl->ready = false;
    m_impl->bootstrapped = false;
    m_impl->isActive = false;
    m_impl->renderer = nullptr;
    m_impl->context = nullptr;
    m_impl->root = nullptr;
}
