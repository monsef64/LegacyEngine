#pragma once

// CEGUI 0.8.7's OpenGL 3 renderer expects libepoxy's small query surface and
// OpenGL declarations. LegacyEngine already owns the GL context and GLAD loader;
// map CEGUI directly onto that loader rather than introducing a second dispatch
// library or a platform OpenGL header.
#include <glad/gl.h>

#include <cstring>

#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_FRAMEBUFFER_BINDING_EXT
#define GL_FRAMEBUFFER_BINDING_EXT GL_FRAMEBUFFER_BINDING
#endif
#ifndef GL_COLOR_ATTACHMENT0_EXT
#define GL_COLOR_ATTACHMENT0_EXT GL_COLOR_ATTACHMENT0
#endif
#ifndef GL_FRAMEBUFFER_EXT
#define GL_FRAMEBUFFER_EXT GL_FRAMEBUFFER
#endif

// The old fixed-function texture-environment calls are present in a shared
// texture implementation, but the LegacyEngine build explicitly disables
// CEGUI's compatibility-profile renderer. OpenGL3Renderer never enters the
// identifier-gated branch that calls this function.
#ifndef GL_TEXTURE_ENV
#define GL_TEXTURE_ENV 0x2300
#endif
#ifndef GL_TEXTURE_ENV_MODE
#define GL_TEXTURE_ENV_MODE 0x2200
#endif
#ifndef GL_MODULATE
#define GL_MODULATE 0x2100
#endif
static inline void legacyCeguiNoopTexEnvf(GLenum, GLenum, GLfloat) {}
#ifndef glTexEnvf
#define glTexEnvf legacyCeguiNoopTexEnvf
#endif

static inline bool epoxy_is_desktop_gl() {
    // The engine creates desktop OpenGL contexts (never OpenGL ES).
    return true;
}

static inline int epoxy_gl_version() {
    if (!glGetString || !glGetIntegerv) {
        return 0;
    }

    GLint major = 0;
    GLint minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    if (major > 0) {
        return major * 10 + minor;
    }

    // GL_MAJOR_VERSION is guaranteed for the engine's 3.3 context, but keep a
    // defensive fallback for contexts where the query is unavailable.
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (!version) {
        return 0;
    }
    while (*version && (*version < '0' || *version > '9')) {
        ++version;
    }
    if (!*version) {
        return 0;
    }
    major = *version++ - '0';
    if (*version == '.') {
        ++version;
    }
    minor = *version >= '0' && *version <= '9' ? *version - '0' : 0;
    return major * 10 + minor;
}

static inline bool epoxy_has_gl_extension(const char* requested) {
    if (!requested || !*requested || !glGetStringi || !glGetIntegerv) {
        return false;
    }

    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint index = 0; index < count; ++index) {
        const auto* extension = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, index));
        if (extension && std::strcmp(extension, requested) == 0) {
            return true;
        }
    }
    return false;
}
