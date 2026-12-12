#include "memory/budget.hpp"
#include "project/tags.hpp"
#include "scripting/gameplay_host.hpp"
#include "scripting/luau_platform.hpp"
#include "scripting/luau_runtime.hpp"
// Standalone game player: no editor windows, asset browser, project saving or tools.
#include "animation/animation_system.hpp"
#include "animation/bone_attachment_system.hpp"
#include "assets/texture_preview.hpp"
#include "audio/audio_system.hpp"
#include "editor/input_settings.hpp"
#include "effects/laser_update.hpp"
#include "gameplay/first_person.hpp"
#include "gameplay/third_person.hpp"
#include "levels/level_system.hpp"
#include "levels/preload_screen.hpp"
#include "navigation/navigation.hpp"
#include "particles/particle_update.hpp"
#include "physics/physics.hpp"
#include "physics/vehicle_visuals.hpp"
#include "platform/application_lifecycle.hpp"
#include "platform/engine_log.hpp"
#include "platform/player_debug_console.hpp"
#include "platform/resident_memory.hpp"
#include "prefabs/prefab.hpp"
#include "project/game_export.hpp"
#include "project/layers.hpp"
#include "project/rendering_settings.hpp"
#include "rendering/renderer.hpp"
#include "rendering/scene_surface.hpp"
#include "rendering/shader_data.hpp"
#include "scene/scene_camera.hpp"
#include "terrain/tree_prefabs.hpp"
#include "ui/gameplay_ui_renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <chrono>
#include <imgui.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace {
std::filesystem::path executablePath() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const auto count = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (!count || count >= path.size()) {
        throw std::runtime_error("Cannot locate game executable");
    }
    path.resize(count);
    return path;
#else
    std::array<char, 4096> path{};
    const auto count = readlink("/proc/self/exe", path.data(), path.size());
    if (count <= 0 || std::size_t(count) >= path.size()) {
        throw std::runtime_error("Cannot locate game executable");
    }
    return std::string(path.data(), std::size_t(count));
#endif
}
void play(SDL_Window* window, Renderer& renderer, const GameExport::Mounted& package) {
    PlayerDebugConsole debugConsole(window, package.metadata.value("debugMode", false));
    World world;
    const ProjectIO::Meshes meshes{renderer.createMesh(makeGrid(32, 1)),
                                   renderer.createMesh(makePlane(16, 16)),
                                   renderer.createMesh(makeBox({1, 1, 1})),
                                   renderer.createMesh(makeSphere(.5f)),
                                   renderer.createMesh(makeCapsule(.5f, 1)),
                                   renderer.createMesh(makeCone(.5f, 1))};
    std::string source, error, assetDirectory;
    OrbitCamera editorCamera;
    if (!ProjectIO::load((package.root / "Game.legacy").string(),
                         world,
                         source,
                         editorCamera,
                         meshes,
                         error,
                         &assetDirectory)) {
        throw std::runtime_error(error);
    }
    AssetManager assets;
    assets.root = package.root / "Assets";
    assets.runtimeFiles = package.files;
    Prefabs::validateLinks(assets, world, meshes);
    updateHierarchy(world);
    LayerSettings layers;
    layers.load(assets);
    TagSettings tags;
    tags.load(assets);
    RenderingSettings rendering;
    rendering.load(assets, true);
    renderer.setShadowSettings(rendering.shadows);
    // GPU instancing is an editor preference; exported games use automatic batching.
    renderer.backfaceCulling = true;
    renderer.setAssetRoot(assets.root);
    TextureQuality::lifecycle(true);
    LevelSystem levels(meshes);
    LevelSystem::active = &levels;
    levels.setRoot(assets.root);
    levels.commit(package.metadata.value("startLevel", std::string{}), false);

    Physics physics;
    Terrains::TreePrefabs terrainTreePrefabs;
    physics.setAssetRoot(assets.root);
    AnimationSystem animations;
    Navigation::System navigation;
    AudioSystem audio;
    InputState input;
    GameplayUIRuntime gameplayUI;
    LuauRuntime scripting;
    scripting.setEditorMode(false);
    configureScriptServices(scripting, world, assets, physics, levels, meshes, [&] {
        return package.metadata.value("name", std::string("Game"));
    });
    scripting.setLogger([](const std::string& text) { SDL_Log("LuauScript: %s", text.c_str()); });

    scripting.setInputQuery(
        [&](const std::string& name, int phase) { return input.button(name, phase); });
    scripting.setMouseLock([&](bool locked) {
        if (locked && !input.enabled) {
            return false;
        }
        return input.lockCursor(locked);
    });
    input.window = window;
    InputSettings bindings;
    bindings.load(assets, input);
    SceneSurface surface;

    auto startSystems = [&] {
        scripting.start(world, assets);
        audio.start(world);
        Particles::reset(world);
        updateHierarchy(world);
        std::uint64_t key = 14695981039346656037ull;
        for (unsigned char c : levels.current()) {
            key ^= c;
            key *= 1099511628211ull;
        }
        const auto nav =
            package.root / "Settings" / ("Navigation_" + std::to_string(key) + ".json");
        navigation.clear();
        if (std::filesystem::is_regular_file(nav)) {
            navigation.load(nav);
        }
    };

    auto preloaded = preloadBeforePlay(
        assets, meshes, ProjectIO::encode(world, source, OrbitCamera{}, meshes), renderer, window);
    startSystems();
    audio.publishPreloaded(std::move(preloaded.audio), assets.root);
    animations.publishPreloaded(std::move(preloaded.clips), assets.root);

    // Window icon on Linux uses the exported PNG. Windows shell/executable icons
    // and version resources are stamped during native export.
#ifndef _WIN32
    try {
        AssetManager icons;
        icons.root = package.root;
        const auto image =
            loadTextureThumbnail(icons, package.metadata.at("icon").get<std::string>());
        auto* icon = SDL_CreateSurfaceFrom(128,
                                           128,
                                           SDL_PIXELFORMAT_RGBA32,
                                           const_cast<unsigned char*>(image.pixels.data()),
                                           128 * 4);
        if (icon) {
            SDL_SetWindowIcon(window, icon);
            SDL_DestroySurface(icon);
        }
    } catch (...) {
    }
#endif
    auto last = SDL_GetTicksNS();
    bool running = true, suspended = false;
    while (running) {

        if (ApplicationLifecycle::quitReady()) {
            break;
        }
        const bool focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        if (!focused) {
            debugConsole.resetInput();

            input.releaseMouse();
            input.clear();
            audio.suspend(true);
            suspended = true;
            SDL_Event wake;
            if (SDL_WaitEvent(&wake)) {
                if (wake.type == SDL_EVENT_QUIT || wake.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    ApplicationLifecycle::requestQuit();
                } else {
                    SDL_PushEvent(&wake);
                }
            }
            // Drain non-close events so a background input event cannot spin forever.
            while (SDL_PollEvent(&wake)) {
                if (wake.type == SDL_EVENT_QUIT || wake.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    ApplicationLifecycle::requestQuit();
                }
            }
            last = SDL_GetTicksNS();
            continue;
        }
        if (suspended) {
            audio.suspend(false);
            suspended = false;
            last = SDL_GetTicksNS();
        }
        const auto now = SDL_GetTicksNS();
        float dt = std::clamp(float(double(now - last) / 1e9), 0.f, .25f);
        last = now;
        int width = 1, height = 1, logicalW = 1, logicalH = 1;
        SDL_GetWindowSizeInPixels(window, &width, &height);
        SDL_GetWindowSize(window, &logicalW, &logicalH);
        if (width <= 0 || height <= 0) {

            SDL_Delay(20);
            continue;
        }
        surface.resize(width, height);

        input.enabled = !debugConsole.visible();
        input.mouseEnabled = !debugConsole.visible();
        renderer.beginFrame();
        input.beginFrame();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            const bool wasConsoleOpen = debugConsole.visible();
            if (debugConsole.event(event)) {
                if (wasConsoleOpen != debugConsole.visible()) {
                    input.releaseMouse();
                    input.clear();
                    input.enabled = !debugConsole.visible();
                    input.mouseEnabled = !debugConsole.visible();
                }
                continue;
            }
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                ApplicationLifecycle::requestQuit();
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F11 &&
                !event.key.repeat) {
                SDL_SetWindowFullscreen(window,
                                        !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
            }
            GameplayUIInputTarget uiTarget;
            uiTarget.window = window;
            uiTarget.width = width;
            uiTarget.height = height;
            uiTarget.layoutWidth = float(std::max(1, logicalW));
            uiTarget.layoutHeight = float(std::max(1, logicalH));
            uiTarget.viewWidth = uiTarget.layoutWidth;
            uiTarget.viewHeight = uiTarget.layoutHeight;
            uiTarget.inputEnabled = input.enabled && input.mouseEnabled && !input.mouseLocked;
            uiTarget.keyboardEnabled = input.enabled && !input.mouseLocked;
            uiTarget.emitEvents = true;
            if (gameplayUI.processEvent(world, assets, event, uiTarget)) {
                if (event.type == SDL_EVENT_KEY_DOWN) {
                    input.suppressKeyboardKey(event.key.scancode);
                }
                continue;
            }
            input.event(event);
        }
        input.enabled = !debugConsole.visible();
        input.mouseEnabled = !debugConsole.visible();
        input.synchronizeKeyboard();
        levels.preload = [&](LevelSystem::Transition& prepared) {
            renderer.setAssetRoot(assets.root);
            return renderer.preloadAssets(prepared.assets);
        };
        if (auto transition = levels.poll()) {

            scripting.stop();
            audio.clear();
            input.releaseMouse();

            world.adopt(std::move(transition->level->world));
            gameplayUI.reset();
            source = transition->level->source;
            physics.reset();
            animations.clear();
            levels.commit(transition->name, false);
            startSystems();
            scripting.postLevel(transition->name);
            // Do not advance native simulation by the old frame or loading time.
            dt = 0;
            last = SDL_GetTicksNS();
            audio.publishPreloaded(std::move(transition->audio), assets.root);
            animations.publishPreloaded(std::move(transition->clips), assets.root);
        }
        if (auto failure = levels.takeFailure()) {
            scripting.postLevel(failure->name, failure->error, true);
            SDL_LogError(
                SDL_LOG_CATEGORY_APPLICATION, "Level load failed: %s", failure->error.c_str());
        }
        world.each<CameraEffects>([&](Entity, CameraEffects& fx) {
            const float step = fx.fadeSpeed * dt;
            if (fx.fadeAmount < fx.fadeTarget) {
                fx.fadeAmount = std::min(fx.fadeTarget, fx.fadeAmount + step);
            } else {
                fx.fadeAmount = std::max(fx.fadeTarget, fx.fadeAmount - step);
            }
        });
        Prefabs::updateDestroyTimers(world, dt);

        scripting.update(dt);
        updateHierarchy(world);
        animations.update(world, assets, dt);
        renderer.updateSkyboxFades(world, dt);
        updateHierarchy(world);
        navigation.update(world, dt);

        updateHierarchy(world);
        Terrains::update(world, assets);
        terrainTreePrefabs.update(world, assets, meshes);
        physics.update(world, dt, [&](float fixed) {
            input.beginFixedInput();
            scripting.fixedUpdate(fixed);
            input.endFixedInput();
            updateCharacterControllers(world, physics);
            updateHierarchy(world);
            BoneAttachments::update(world, assets);
            updateHierarchy(world);
        });
        if (physics.fault() != Physics::Fault::None) {
            // Fail closed at the owner boundary; do not run gameplay against an
            // unavailable collider world or dispatch an incomplete event stream.
            throw std::runtime_error(physics.faultMessage());
        }
        dispatchScriptContacts(scripting, physics);
        updateHierarchy(world);
        Vehicles::updateWheelMeshes(world, dt);
        updateHierarchy(world);
        float mouseX = 0, mouseY = 0;
        SDL_GetMouseState(&mouseX, &mouseY);
        const float u = input.mouseLocked ? .5f : mouseX / std::max(1, logicalW);
        const float v = input.mouseLocked ? .5f : mouseY / std::max(1, logicalH);
        const bool uiOwnsPointer = gameplayUI.capturesPointer(
            world,
            mouseX,
            mouseY,
            float(std::max(1, logicalW)),
            float(std::max(1, logicalH)),
            input.enabled && input.mouseEnabled && !input.mouseLocked);
        scripting.postMouse(
            uiOwnsPointer ? Entity{}
                          : scriptMousePick(world,
                                            physics,
                                            u,
                                            v,
                                            input.enabled && input.mouseEnabled),
            uiOwnsPointer ? false : input.mousePressed[1],
            uiOwnsPointer ? false : input.mouseReleased[1]);
        const auto active = activeCamera(world);
        if (const auto* tps = world.tryGet<TPSCamera>(active);
            tps && tps->enabled && tps->lockMouse && input.enabled && !input.mouseLocked) {
            input.lockCursor(true);
        }
        updateFPSCameras(world, dt, input);
        updateTPSCameras(world, physics, dt, input);
        updateRecoil(world, dt);
        BoneAttachments::update(world, assets);
        updateHierarchy(world);
        updateCameras(world, dt);
        updateHierarchy(world);
        audio.update(world, assets, true);
        world.each<AudioSource>([](Entity, AudioSource& source) { source.pendingEvents.clear(); });
        physics.update(world,
                       0); // Match editor collider synchronization after parent/camera motion.
        Lasers::update(world, physics);
        Particles::update(world,
                          dt,
                          true,
                          false,
                          {},
                          1,
                          [&](Entity emitter, const Ray& ray, float distance, RayHit& hit) {
                              return physics.raycast(ray, distance, hit, [&](Entity other) {
                                  return other != emitter && isActive(world, other);
                              });
                          });
        glBindFramebuffer(GL_FRAMEBUFFER, surface.framebuffer);
        glDisable(GL_SCISSOR_TEST);
        glViewport(0, 0, width, height);
        glClearColor(.1f, .1f, .1f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const auto camera = activeCamera(world);
        if (camera != Entity{} && world.has<Transform>(camera)) {
            auto& c = world.get<Camera>(camera);
            c.aspect = float(width) / height;
            const auto pose = recoilCameraPose(world, camera, world.get<Transform>(camera));
            renderer.draw(world,
                          cameraMatrix(pose, c),
                          std::max(1, int(width * c.viewportWidth)),
                          std::max(1, int(height * c.viewportHeight)),
                          cameraEye(pose, c),
                          int(c.viewportX * width),
                          int((1 - c.viewportY - c.viewportHeight) * height),
                          false,
                          world.tryGet<CameraEffects>(camera),
                          (std::uint64_t(camera.generation) << 32) | camera.index);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, surface.framebuffer);

        GameServices::finishFrame(surface.framebuffer, width, height);
        renderGameplayUIOverlay(world,
                                gameplayUI,
                                assets,
                                width,
                                height,
                                float(std::max(1, logicalW)),
                                float(std::max(1, logicalH)),
                                mouseX,
                                mouseY,
                                input.enabled && input.mouseEnabled && !input.mouseLocked,
                                true);
        debugConsole.draw();

        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, surface.framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        glBlitFramebuffer(
            0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        SDL_GL_SwapWindow(window);
        GameServices::paceFrame(now);
    }
    levels.suspended = true;

    input.releaseMouse();

    scripting.stop();
    audio.clear();
    TextureQuality::lifecycle(false);
}
} // namespace
int main(int argc, char** argv) {
    bool validatePackage = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--validate-package") == 0) {
            validatePackage = true;
        } else if (std::strcmp(argv[i], "-debug") != 0) {
            std::fprintf(stderr, "Unknown player argument: %s\n", argv[i]);
            return 1;
        }
    }
    (void)
        LowMemory::coreBudget(); // initialize before worker-pool statics so it outlives worker jobs
    {
        std::error_code ec;
        const auto config = std::filesystem::path("config") / "memory-budget.ini";
        if (std::filesystem::exists(config, ec)) {
            std::string error;
            if (!LowMemory::coreBudget().configure(config, error)) {
                std::fprintf(stderr, "Memory config: %s\n", error.c_str());
            }
        }
    }

    EngineLog::initialize();
    SDL_Log("Starting exported LegacyPlayer");
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    int result = 1;
    const auto original = std::filesystem::current_path();
    GameExport::Mounted package;
    try {
        GameExport::mount(executablePath(), package);
        if (validatePackage) {
            // Offline export integrity/native-path check, deliberately no SDL
            // video/audio or OpenGL initialization. Not a gameplay/RSS benchmark.
            AssetManager assets;
            assets.root = package.root / "Assets";
            assets.runtimeFiles = package.files;
            const auto names = assets.files();
            for (const auto& name : names) {
                (void)assets.resolve(name);
            }
            World world;
            std::string source, error, directory;
            OrbitCamera camera;
            if (!ProjectIO::load((package.root / "Game.legacy").string(),
                                 world,
                                 source,
                                 camera,
                                 ProjectIO::Meshes{},
                                 error,
                                 &directory)) {
                throw std::runtime_error(error);
            }
            ResidentMemory memory;
            memory.capture();
            std::printf("PACKAGE_VALIDATION_OK assets=%zu rss_bytes=%llu cpu_only=1\n",
                        names.size(),
                        static_cast<unsigned long long>(memory.total.rss));
            return 0;
        }
        std::filesystem::current_path(package.root / "Engine");
        engineDataRoot = package.root / "Engine" / "data";
#ifdef __linux__
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11,wayland");
        SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_ALLOW_LIBDECOR, "1");
#endif
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        window = SDL_CreateWindow(package.metadata.at("name").get<std::string>().c_str(),
                                  1280,
                                  720,
                                  SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                      SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (window) {
            SDL_SetWindowBordered(window, true);
        }
        if (!window || (context = SDL_GL_CreateContext(window)) == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SetSwapInterval(1);
        ImGui::CreateContext();
        {
            Renderer renderer;
            if (!renderer.init()) {
                throw std::runtime_error("OpenGL renderer initialization failed");
            }
            try {
                play(window, renderer, package);
            } catch (...) {
                renderer.shutdown();
                throw;
            }
            renderer.shutdown();
        }
        result = 0;
    } catch (const std::exception& error) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Game player: %s", error.what());
        if (!validatePackage) {
            SDL_ShowSimpleMessageBox(
                SDL_MESSAGEBOX_ERROR, "Game failed to start", error.what(), window);
        }
    }
    if (ImGui::GetCurrentContext()) {
        ImGui::DestroyContext();
    }
    if (context) {
        SDL_GL_DestroyContext(context);
    }
    if (window) {
        SDL_DestroyWindow(window);
    }
    LowMemory::releaseTraversalScratch();
    SDL_Quit();
    std::error_code ec;
    std::filesystem::current_path(original, ec);
    return result;
}
