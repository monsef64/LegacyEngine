// Explicit RmlUi/OpenGL integration check. Run with a real display or an
// offscreen OpenGL-capable SDL driver; exit 77 means no context was available.
#include "assets/assets.hpp"
#include "core/ecs.hpp"
#include "ui/canvas_renderer.hpp"

#include <SDL3/SDL.h>
#include <glad/gl.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
bool checkGl(const char* label) {
    const GLenum error = glGetError();
    if (error == GL_NO_ERROR) {
        return true;
    }
    std::fprintf(stderr, "OpenGL error after %s: 0x%04x\n", label, unsigned(error));
    return false;
}

bool openWindow(SDL_Window*& window, SDL_GLContext& context) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    window = SDL_CreateWindow("Canvas UI render validation",
                              160,
                              160,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }
    context = SDL_GL_CreateContext(window);
    if (!context) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return false;
    }
    if (!SDL_GL_MakeCurrent(window, context)) {
        std::fprintf(stderr, "SDL_GL_MakeCurrent failed: %s\n", SDL_GetError());
        return false;
    }
    if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(SDL_GL_GetProcAddress))) {
        std::fprintf(stderr, "gladLoadGL failed\n");
        return false;
    }
    return checkGl("OpenGL context initialization");
}

bool createTarget(GLuint& framebuffer, GLuint& colorTexture) {
    glGenTextures(1, &colorTexture);
    glBindTexture(GL_TEXTURE_2D, colorTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 128, 128, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,
                           GL_COLOR_ATTACHMENT0,
                           GL_TEXTURE_2D,
                           colorTexture,
                           0);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "Offscreen framebuffer is incomplete: 0x%04x\n", unsigned(status));
        return false;
    }
    glViewport(0, 0, 128, 128);
    glClearColor(18.f / 255.f, 28.f / 255.f, 43.f / 255.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT);
    return checkGl("offscreen target allocation");
}

bool verifyTarget(GLuint framebuffer) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFinish();
    if (!checkGl("RmlUi frame completion")) {
        return false;
    }
    std::array<unsigned char, 4> panel{}, background{};
    glReadPixels(64, 64, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, panel.data());
    glReadPixels(4, 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, background.data());
    if (!checkGl("offscreen framebuffer readback")) {
        return false;
    }
    const bool panelDrawn = panel[0] > 220 && panel[1] < 40 && panel[2] < 40 && panel[3] > 240;
    const bool backgroundPreserved = std::abs(int(background[0]) - 18) < 3 &&
                                     std::abs(int(background[1]) - 28) < 3 &&
                                     std::abs(int(background[2]) - 43) < 3 &&
                                     background[3] > 240;
    if (!panelDrawn || !backgroundPreserved) {
        std::fprintf(stderr,
                     "Canvas framebuffer composite mismatch: panel=(%u,%u,%u,%u), "
                     "background=(%u,%u,%u,%u)\n",
                     panel[0], panel[1], panel[2], panel[3],
                     background[0], background[1], background[2], background[3]);
        return false;
    }
    return true;
}
} // namespace

int main() {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    if (!openWindow(window, context)) {
        if (context) SDL_GL_DestroyContext(context);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        std::puts("Canvas UI GL validation skipped: no usable OpenGL context");
        return 77;
    }

    const auto temp = std::filesystem::temp_directory_path() /
                      ("legacy-canvas-gl-" + std::to_string(
                           std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto assetRoot = temp / "Assets";
    const auto document = assetRoot / "UI" / "test.rml";
    std::filesystem::create_directories(document.parent_path());
    {
        std::ofstream out(document, std::ios::binary);
        out << "<rml><head></head><body><div style=\"position:absolute;left:24px;top:24px;"
               "width:80px;height:80px;background-color:#ff0000;\"></div></body></rml>";
    }

    GLuint framebuffer = 0;
    GLuint colorTexture = 0;
    bool ok = createTarget(framebuffer, colorTexture);
    if (ok) {
        World world;
        const Entity entity = world.create();
        world.add(entity, Canvas{true, "UI/test.rml", ""});

        {
            AssetManager assets;
            assets.root = assetRoot;
            CanvasRuntime runtime;
            runtime.render(world, assets, 128, 128, 128.f, 128.f, false);
            // Runtime and its GL-backed RmlUi context are destroyed before the
            // owning window/context leaves scope.
        }
        ok = checkGl("CanvasRuntime::render") && verifyTarget(framebuffer);
    }
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    if (colorTexture) glDeleteTextures(1, &colorTexture);
    std::filesystem::remove_all(temp);
    if (context) SDL_GL_DestroyContext(context);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();

    if (ok) {
        std::puts("Canvas RmlUi/OpenGL framebuffer validation passed");
        return 0;
    }
    return 1;
}
