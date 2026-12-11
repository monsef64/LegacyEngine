include(FetchContent)

# RmlUi is used as Core plus its GL3/SDL platform sources. The project supplies
# the OpenGL loader and patches GL3 presentation to composite into the engine's
# current gameplay framebuffer instead of framebuffer zero.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(RMLUI_SAMPLES OFF CACHE BOOL "" FORCE)
set(RMLUI_LUA_BINDINGS OFF CACHE BOOL "" FORCE)
set(RMLUI_FONT_ENGINE "freetype" CACHE STRING "" FORCE)
set(RMLUI_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
set(RMLUI_COMPILER_OPTIONS OFF CACHE BOOL "" FORCE)
set(RMLUI_TRACY_PROFILING OFF CACHE BOOL "" FORCE)
set(RMLUI_INSTALL_LICENSES_AND_BUILD_INFO OFF CACHE BOOL "" FORCE)

if(PRECOMPILED_LIBS)
  # The dependency SDK contains the pinned Core/FreeType and SDL/GL3 backend
  # archives. Do not fetch or compile third-party sources in binary-SDK mode.
  foreach(required_target IN ITEMS Core freetype legacy_rmlui_platform)
    if(NOT TARGET ${required_target})
      message(FATAL_ERROR
        "Precompiled dependency SDK is missing ${required_target}; rebuild it from this source revision")
    endif()
  endforeach()
  if(NOT TARGET RmlUi::Core)
    add_library(RmlUi::Core ALIAS Core)
  endif()
  if(NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype)
  endif()
else()
  # Pin a static FreeType build so exported players do not depend on whichever
  # shared FreeType library happened to be installed on the build host.
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
  FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG VER-2-13-3
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(freetype)
  if(TARGET freetype AND NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype)
  endif()
  if(NOT TARGET Freetype::Freetype)
    message(FATAL_ERROR "Pinned FreeType did not define a usable Freetype::Freetype target")
  endif()

  FetchContent_Declare(rmlui
    GIT_REPOSITORY https://github.com/mikke89/RmlUi.git
    GIT_TAG 6.2
    GIT_SHALLOW TRUE
    PATCH_COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_LIST_DIR}/../scripts/patch_rmlui.py" .)
  FetchContent_MakeAvailable(rmlui)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/../patches/rmlui-6.2-gameplay-framebuffer.patch"
    "${CMAKE_CURRENT_LIST_DIR}/../scripts/patch_rmlui.py")

  # Build the upstream platform adapters into the SDK so consumer builds do not
  # need RmlUi source. glad is engine-owned: it is linked by the final target.
  add_library(legacy_rmlui_platform STATIC
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Platform_SDL.cpp"
    "${rmlui_SOURCE_DIR}/Backends/RmlUi_Renderer_GL3.cpp")
  target_include_directories(legacy_rmlui_platform
    PUBLIC "${rmlui_SOURCE_DIR}/Backends"
    PRIVATE third_party/glad/include)
  target_compile_definitions(legacy_rmlui_platform PRIVATE
    RMLUI_SDL_VERSION_MAJOR=3
    "RMLUI_GL3_CUSTOM_LOADER=\"glad/gl.h\"")
  target_link_libraries(legacy_rmlui_platform PUBLIC rmlui_core SDL3::SDL3)
endif()

add_library(legacy_rmlui STATIC src/ui/gameplay_ui_renderer.cpp)
target_include_directories(legacy_rmlui
  PUBLIC src
  PRIVATE third_party/stb "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(legacy_rmlui PRIVATE RMLUI_SDL_VERSION_MAJOR=3)
target_link_libraries(legacy_rmlui PUBLIC
  RmlUi::Core legacy_rmlui_platform SDL3::SDL3 glad
  legacy_thumbnails legacy_scripting legacy_imgui)
