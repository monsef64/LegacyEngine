cmake_minimum_required(VERSION 3.20...3.31)

# VERSION is the local development baseline. Release CI overrides it with the
# validated tag version, so the archive and About window always agree.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LEGACY_BASE_VERSION LIMIT_COUNT 1)
if(NOT LEGACY_BASE_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
  message(FATAL_ERROR "VERSION must contain MAJOR.MINOR.PATCH")
endif()
project(LegacyEngine VERSION ${LEGACY_BASE_VERSION} LANGUAGES C CXX)
# Default builds exclude validation executables and CTest integration.
# Override old caches too, before configuring third-party dependencies.
set(BUILD_TESTING OFF CACHE BOOL "Test compilation is not supported" FORCE)
set(LEGACY_ENGINE_VERSION "${PROJECT_VERSION}-dev" CACHE STRING "Engine version displayed in About")
if(NOT LEGACY_ENGINE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*)?$")
  message(FATAL_ERROR "Invalid LEGACY_ENGINE_VERSION")
endif()
configure_file(src/core/engine_version.hpp.in generated/engine_version.hpp @ONLY)

# Single-config generators (Makefiles, Ninja) build unoptimised code unless a
# build type is chosen, so default to Release.
get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT is_multi_config AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Preserve every feature while allowing the linker to discard unreachable code
# inside static dependency objects. Debug builds retain their normal layout.
option(LEGACY_SMALL_RELEASE "Remove unused code/data from optimized GNU/Clang builds" ON)
if(LEGACY_SMALL_RELEASE AND NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND
   (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  add_compile_options(
    "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-ffunction-sections>"
    "$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-fdata-sections>")
  add_link_options("$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-Wl,--gc-sections>")
endif()

# A separate, opt-in distribution for legacy Windows hardware. It must be built
# with MinGW-w64/MSVCRT; the usual UCRT64 package is not the Win7 distribution.
option(LEGACY_WINDOWS7 "Target Windows 7 SP1 x64 (experimental; audit packaged imports)" OFF)
option(LEGACY_LOW_END_DEFAULTS "Use lower-cost shadow defaults for new projects" ${LEGACY_WINDOWS7})
if(LEGACY_WINDOWS7)
  if(NOT WIN32 OR NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "LEGACY_WINDOWS7 requires a 64-bit MinGW-w64 Windows toolchain")
  endif()
  add_compile_definitions(WINVER=0x0601 _WIN32_WINNT=0x0601 NTDDI_VERSION=0x06010100)
  add_link_options(-Wl,--major-os-version,6,--minor-os-version,1,--major-subsystem-version,6,--minor-subsystem-version,1)
  # This engine uses OpenGL directly, never SDL_Renderer or SDL_GPU. Avoid
  # linking unused D3D12/Vulkan renderer backends into the legacy package.
  set(SDL_RENDER OFF CACHE BOOL "" FORCE)
  set(SDL_GPU OFF CACHE BOOL "" FORCE)
  set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
  set(LEGACY_VENDORED_SDL ON CACHE BOOL "" FORCE)
  if(DEFINED ENV{MSYSTEM} AND NOT "$ENV{MSYSTEM}" STREQUAL "MINGW64")
    message(FATAL_ERROR "Build LEGACY_WINDOWS7 in the MSYS2 MINGW64/MSVCRT shell, not UCRT64")
  endif()
endif()
if(LEGACY_LOW_END_DEFAULTS)
  add_compile_definitions(LEGACY_LOW_END_DEFAULTS=1)
endif()

option(PRECOMPILED_LIBS "Use a binary dependency SDK; never build fetched dependencies" OFF)
if(PRECOMPILED_LIBS)
  include(cmake/PrecompiledLibraries.cmake)
endif()

include(FetchContent)
if(NOT PRECOMPILED_LIBS)
  # Mesh simplification is invoked only by the user's Generate LODs action.
  set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
  set(MESHOPT_BUILD_GLTFPACK OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(meshoptimizer
    URL https://github.com/zeux/meshoptimizer/archive/refs/tags/v0.22.tar.gz)
  FetchContent_MakeAvailable(meshoptimizer)
  set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
  set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
  set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(recastnavigation
    URL https://github.com/recastnavigation/recastnavigation/archive/refs/tags/v1.6.0.tar.gz)
  # Recast 1.6 declares a pre-3.5 minimum; keep its policy floor compatible
  # with CMake 4 without changing the fetched source or requiring an old CMake.
  if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.0 AND NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  endif()
  FetchContent_MakeAvailable(recastnavigation)
endif()

add_library(legacy_navigation STATIC src/navigation/navigation.cpp)
target_include_directories(legacy_navigation PUBLIC src)
target_link_libraries(legacy_navigation PUBLIC legacy_json PRIVATE Recast Detour)

if(NOT PRECOMPILED_LIBS)
  # --- SDL3 (window, input, OpenGL context) -----------------------------------
  #
  # An installed SDL3 is used when there is one. Otherwise, or when
  # LEGACY_VENDORED_SDL is ON, SDL3 is downloaded and linked statically, which
  # gives an executable that does not need SDL3 installed to run.

  option(LEGACY_VENDORED_SDL "Download SDL3 and link it statically, even if SDL3 is installed" OFF)
  set(LEGACY_SDL_TAG "release-3.4.20" CACHE STRING "SDL3 git tag to download when SDL3 is vendored")

  if(NOT LEGACY_VENDORED_SDL)
    find_package(SDL3 CONFIG QUIET)
  endif()

  if(SDL3_FOUND)
    message(STATUS "LegacyEngine: using the installed SDL3 ${SDL3_VERSION}")
  else()
    message(STATUS "LegacyEngine: downloading SDL3 ${LEGACY_SDL_TAG} (this takes a moment)")
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
      SDL3
      GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
      GIT_TAG ${LEGACY_SDL_TAG}
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3)
  endif()

  # --- Jolt physics (static, portable CPU baseline) ----------------------------
  set(BUILD_SHARED_LIBS OFF)
  set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
  set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
  set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
  # Engine collision overlays use our wireframes, not Jolt's debug renderer.
  # Scene serialization uses ProjectIO JSON, not Jolt ObjectStream.
  # The maintained memory-admission fork uses RAII across allocation failure.
  set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
  set(CPP_RTTI_ENABLED OFF CACHE BOOL "" FORCE)
  set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
  set(DEBUG_RENDERER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
  set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
  set(PROFILER_IN_DISTRIBUTION OFF CACHE BOOL "" FORCE)
  set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
  set(USE_SSE4_1 OFF CACHE BOOL "" FORCE)
  set(USE_SSE4_2 OFF CACHE BOOL "" FORCE)
  set(USE_F16C OFF CACHE BOOL "" FORCE)
  set(USE_LZCNT OFF CACHE BOOL "" FORCE)
  set(USE_TZCNT OFF CACHE BOOL "" FORCE)
  set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
  set(USE_AVX OFF CACHE BOOL "" FORCE)
  set(USE_AVX2 OFF CACHE BOOL "" FORCE)
  set(USE_AVX512 OFF CACHE BOOL "" FORCE)
  set(USE_FMADD OFF CACHE BOOL "" FORCE)
  set(JPH_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
  set(JPH_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(jolt
    URL https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v5.3.0.tar.gz
    SOURCE_SUBDIR Build)
  FetchContent_MakeAvailable(jolt)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  execute_process(COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_jolt.py" "${jolt_SOURCE_DIR}"
    RESULT_VARIABLE _jolt_patch_result)
  if(NOT _jolt_patch_result EQUAL 0)
    message(FATAL_ERROR "Pinned Jolt memory fork could not be applied")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/jolt/0001-update-admission.patch"
    "${CMAKE_CURRENT_SOURCE_DIR}/patches/jolt/manifest.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_jolt.py")
  # Limit IPO to physics: whole-editor LTO is expensive on low-memory builders.
  option(LEGACY_PHYSICS_LTO "Link-time optimize static Jolt in optimized builds" ON)
  if(LEGACY_PHYSICS_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT LEGACY_IPO_SUPPORTED OUTPUT LEGACY_IPO_ERROR LANGUAGES CXX)
    if(LEGACY_IPO_SUPPORTED)
      set_target_properties(Jolt PROPERTIES
        INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE
        INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL TRUE)
    else()
      message(STATUS "Jolt IPO unavailable; section garbage collection remains enabled: ${LEGACY_IPO_ERROR}")
    endif()
  endif()

  # Static Assimp, with only the four supported source extensions enabled.
  set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
  set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
  set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
  set(ASSIMP_NO_EXPORT ON CACHE BOOL "" FORCE)
  set(ASSIMP_DOUBLE_PRECISION OFF CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_ALL_EXPORTERS_BY_DEFAULT OFF CACHE BOOL "" FORCE)
  get_cmake_property(legacy_cache_variables CACHE_VARIABLES)
  foreach(variable IN LISTS legacy_cache_variables)
    if(variable MATCHES "^ASSIMP_BUILD_.*_IMPORTER$")
      set(${variable} OFF CACHE BOOL "" FORCE)
    endif()
  endforeach()
  set(ASSIMP_BUILD_OBJ_IMPORTER ON CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_GLTF_IMPORTER ON CACHE BOOL "" FORCE)
  set(ASSIMP_BUILD_FBX_IMPORTER ON CACHE BOOL "" FORCE)
  FetchContent_Declare(assimp
    URL https://github.com/assimp/assimp/archive/refs/tags/v5.4.3.tar.gz)
  FetchContent_MakeAvailable(assimp)
  # The document/image code also consumes this static ABI directly.
  target_include_directories(zlibstatic PUBLIC
    $<BUILD_INTERFACE:${assimp_SOURCE_DIR}/contrib/zlib>
    $<BUILD_INTERFACE:${assimp_BINARY_DIR}/contrib/zlib>)
  set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
  FetchContent_Declare(zstd
    URL https://github.com/facebook/zstd/archive/refs/tags/v1.5.7.tar.gz
    SOURCE_SUBDIR build/cmake)
  FetchContent_MakeAvailable(zstd)

endif()

add_library(legacy_models STATIC src/models/model_import.cpp
  src/models/source_scene.cpp src/models/source_assimp.cpp)
target_include_directories(legacy_models PUBLIC src)
target_sources(legacy_models PRIVATE src/models/mesh_lod.cpp src/models/texture_mips.cpp)
target_include_directories(legacy_models PRIVATE third_party/stb)
target_link_libraries(legacy_models PUBLIC legacy_json PRIVATE assimp::assimp meshoptimizer)

# Opt-in allocation poisoning and shutdown leak diagnostics for low-memory adopters.
option(LEGACY_MEMORY_DEBUG "Poison low-memory allocations and report live owners" OFF)
add_library(legacy_low_memory STATIC
  src/memory/budget.cpp src/memory/arena.cpp src/memory/pool.cpp src/memory/tracked_allocator.cpp src/memory/paged_storage.cpp
  src/memory/handles.cpp src/memory/resource_cache.cpp src/memory/resource_lease.cpp src/memory/package.cpp src/memory/mapped_file.cpp src/memory/traversal_scratch.cpp
  src/memory/level_memory.cpp src/memory/hot_data.cpp src/particles/particle_storage.cpp)
target_include_directories(legacy_low_memory PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(legacy_models PUBLIC legacy_low_memory)
target_link_libraries(legacy_navigation PUBLIC legacy_low_memory)
if(LEGACY_MEMORY_DEBUG)
  target_compile_definitions(legacy_low_memory PUBLIC LEGACY_MEMORY_DEBUG=1)
endif()

# --- GLAD (OpenGL function loader) ------------------------------------------
#
# Generated code, see third_party/glad/README.md.

add_library(glad STATIC third_party/glad/src/gl.c)
target_include_directories(glad SYSTEM PUBLIC third_party/glad/include)
add_library(legacy_gl_resources STATIC src/rendering/gl_object_cache.cpp)
target_include_directories(legacy_gl_resources PUBLIC src)
target_link_libraries(legacy_gl_resources PUBLIC legacy_low_memory glad)

# --- Dear ImGui (SDL3 + OpenGL3 backends) -----------------------------------
if(NOT PRECOMPILED_LIBS)
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.5-docking
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(imgui)
endif()
if(NOT PRECOMPILED_LIBS)
  add_library(legacy_imgui_core STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp)
  target_include_directories(legacy_imgui_core SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_link_libraries(legacy_imgui_core PUBLIC SDL3::SDL3)
endif()
add_library(legacy_imgui STATIC src/ui/imgui_opengl3.cpp)
target_link_libraries(legacy_imgui PUBLIC legacy_imgui_core SDL3::SDL3 glad ${CMAKE_DL_LIBS})

# --- ImGuizmo (transform handles, pinned for reproducible builds) -----------
if(NOT PRECOMPILED_LIBS)
  FetchContent_Declare(imguizmo
    GIT_REPOSITORY https://github.com/CedricGuillemet/ImGuizmo.git
    GIT_TAG 105e4fde45e4e74aae8973d98750820ef7aca7e2)
  set(IMGUIZMO_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(imguizmo)
  target_link_libraries(imguizmo PUBLIC legacy_imgui_core)
endif()

find_package(Threads REQUIRED)
target_link_libraries(legacy_low_memory PUBLIC Threads::Threads)
add_library(legacy_miniaudio STATIC src/audio/miniaudio.cpp)
target_include_directories(legacy_miniaudio SYSTEM PUBLIC third_party/miniaudio)
target_link_libraries(legacy_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX)
  target_link_libraries(legacy_miniaudio PUBLIC m)
endif()
add_library(legacy_audio STATIC src/audio/audio_clip.cpp src/audio/audio_output.cpp)
target_include_directories(legacy_audio PUBLIC src)
target_link_libraries(legacy_audio PUBLIC legacy_miniaudio legacy_low_memory)


add_library(legacy_thumbnails STATIC src/assets/texture_preview.cpp src/assets/image_import.cpp)
target_include_directories(legacy_thumbnails PUBLIC src PRIVATE third_party/stb)
target_link_libraries(legacy_thumbnails PUBLIC SDL3::SDL3 glad Threads::Threads legacy_json)
target_link_libraries(legacy_imgui PUBLIC legacy_thumbnails)

# SIMD parser with a compatibility DOM bridge (no second text parse).
add_library(legacy_simdjson STATIC third_party/simdjson/simdjson.cpp)
target_include_directories(legacy_simdjson SYSTEM PUBLIC third_party/simdjson)
add_library(legacy_json STATIC src/project/json_io.cpp src/project/model_container.cpp)
target_sources(legacy_json PRIVATE src/assets/image_write.cpp)
target_include_directories(legacy_json PUBLIC src)
target_link_libraries(legacy_json PUBLIC legacy_low_memory PRIVATE legacy_simdjson zlibstatic libzstd_static legacy_models)
# Level storage/transitions have no dependency on Lua or the editor.
add_library(legacy_levels STATIC src/levels/level_system.cpp)
target_include_directories(legacy_levels PUBLIC src)
target_link_libraries(legacy_levels PUBLIC legacy_json legacy_audio legacy_low_memory Threads::Threads
                                    PRIVATE SDL3::SDL3)
target_link_libraries(legacy_imgui PUBLIC legacy_json)

add_library(legacy_material_textures STATIC src/rendering/material_textures.cpp src/rendering/skybox_renderer.cpp)
target_link_libraries(legacy_material_textures PUBLIC legacy_low_memory legacy_gl_resources)
target_include_directories(legacy_material_textures PUBLIC src PRIVATE third_party/stb)
target_link_libraries(legacy_material_textures PUBLIC legacy_thumbnails)

# Authenticated game data packages (Monocypher 4.0.2, BSD-2-Clause).
add_library(legacy_lz4 STATIC third_party/lz4/lz4.c)
target_include_directories(legacy_lz4 PUBLIC third_party/lz4)
add_library(legacy_game_export STATIC src/project/game_export.cpp third_party/monocypher/monocypher.c)
target_include_directories(legacy_game_export PUBLIC src PRIVATE third_party/monocypher)
target_link_libraries(legacy_game_export PUBLIC legacy_json PRIVATE libzstd_static legacy_lz4 legacy_low_memory)
if(WIN32)
  target_link_libraries(legacy_game_export PRIVATE bcrypt)
endif()

# --- Luau -------------------------------------------------------------
include(cmake/Luau.cmake)

# --- LegacyEngine -----------------------------------------------------------


add_executable(LegacyEngine
  src/app/main.cpp
  src/rendering/mesh.cpp
  src/physics/physics.cpp
  src/rendering/renderer.cpp
  src/terrain/cdlod.cpp
  src/editor/transform_editor.cpp
)
# GUI subsystem prevents a console flashing at startup. SDL_main supplies WinMain;
# -debug explicitly attaches/allocates a console at runtime instead.
if(WIN32)
  set_target_properties(LegacyEngine PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
# Native integrated editor is editor-only; no UI is linked into gameplay scripts.
target_sources(LegacyEngine PRIVATE third_party/texteditor/TextEditor.cpp)
target_include_directories(LegacyEngine PRIVATE third_party/texteditor)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/luau-api.json" LEGACY_EDITOR_API)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/extensions/legacyengine-luau/definitions/legacyengine.d.luau" LEGACY_EDITOR_TYPES)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/script_editor_api.hpp"
  "#pragma once\ninline constexpr const char* scriptEditorApi = R\"LEGACYAPI(${LEGACY_EDITOR_API})LEGACYAPI\";\ninline constexpr const char* scriptEditorTypes = R\"LEGACYTYPES(${LEGACY_EDITOR_TYPES})LEGACYTYPES\";\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/data/luau-api.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/extensions/legacyengine-luau/definitions/legacyengine.d.luau")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/third_party/robotomono/RobotoMono.ttf" LEGACY_CODE_FONT_HEX HEX)
string(REGEX REPLACE "(..)" "0x\\1," LEGACY_CODE_FONT_BYTES "${LEGACY_CODE_FONT_HEX}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/editor_code_font.hpp"
  "#pragma once\ninline const unsigned char editorCodeFontData[] = {${LEGACY_CODE_FONT_BYTES}};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/robotomono/RobotoMono.ttf")
# Embed the UI font so release binaries need no external asset directory.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/roboto/Roboto-Regular.ttf")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/third_party/roboto/Roboto-Regular.ttf" LEGACY_FONT_HEX HEX)
string(REGEX REPLACE "(..)" "0x\\1," LEGACY_FONT_BYTES "${LEGACY_FONT_HEX}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/editor_font.hpp"
  "#pragma once\ninline const unsigned char editorFontData[] = {${LEGACY_FONT_BYTES}};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fontawesome/fa-solid-900.ttf")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/third_party/fontawesome/fa-solid-900.ttf" LEGACY_ICON_HEX HEX)
string(REGEX REPLACE "(..)" "0x\\1," LEGACY_ICON_BYTES "${LEGACY_ICON_HEX}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/editor_icons.hpp" "#pragma once\ninline const unsigned char editorIconData[] = {${LEGACY_ICON_BYTES}};\n")
target_include_directories(LegacyEngine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(legacy_scripting PUBLIC legacy_low_memory)
target_link_libraries(LegacyEngine PRIVATE legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt glad legacy_imgui imguizmo legacy_levels legacy_audio legacy_material_textures legacy_models meshoptimizer legacy_navigation)

target_link_libraries(LegacyEngine PRIVATE legacy_game_export)

# Native standalone player template, configured and renamed by File > Export.
add_executable(LegacyPlayer src/app/player.cpp src/rendering/mesh.cpp src/physics/physics.cpp src/rendering/renderer.cpp src/terrain/cdlod.cpp)
target_include_directories(LegacyPlayer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(LegacyPlayer PRIVATE legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt glad legacy_imgui legacy_levels legacy_audio legacy_material_textures legacy_models meshoptimizer legacy_navigation legacy_game_export)
add_custom_command(TARGET LegacyPlayer POST_BUILD
  COMMAND ${CMAKE_COMMAND} -DPLAYER=$<TARGET_FILE:LegacyPlayer> -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/player_template.cmake")
if(WIN32)
  set_target_properties(LegacyPlayer PROPERTIES WIN32_EXECUTABLE TRUE)
endif()


if(MSVC)
  target_compile_options(LegacyEngine PRIVATE /W4)
else()
  # Components are structs whose members have default values. Leaving the last
  # ones out, as in Transform{position}, is intended.
  target_compile_options(LegacyEngine PRIVATE
    -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
endif()

# Engine-owned GLSL lives in data/, beside the editor and player binaries.
add_custom_target(engine_data ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "${CMAKE_CURRENT_BINARY_DIR}/data")
add_dependencies(LegacyEngine engine_data)
add_dependencies(LegacyPlayer engine_data)

# Multi-config generators place executables in a configuration subdirectory.
foreach(runtime_target LegacyEngine LegacyPlayer)
  if(TARGET ${runtime_target})
    add_custom_command(TARGET ${runtime_target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:${runtime_target}>/data")
  endif()
endforeach()

# Opt-in CPU benchmark; not part of runtime packaging.
option(LEGACY_BUILD_BENCHMARKS "Build CPU render-setup benchmarks" OFF)
if(LEGACY_BUILD_BENCHMARKS)
  add_executable(render_setup_benchmark benchmarks/render_setup.cpp)
  target_include_directories(render_setup_benchmark PRIVATE src)
endif()

# Explicit manual CPU checks; never included in normal builds or runtime packages.
option(LEGACY_BUILD_CPU_VALIDATION "Enable standalone CPU lifecycle/streaming validation" OFF)
if(LEGACY_BUILD_CPU_VALIDATION)
  include(cmake/CpuValidation.cmake)
endif()

option(LEGACY_BUILD_DEPENDENCY_SDK "Export fetched dependency binaries for distribution" OFF)
if(LEGACY_BUILD_DEPENDENCY_SDK)
  if(PRECOMPILED_LIBS)
    message(FATAL_ERROR "SDK production requires PRECOMPILED_LIBS=OFF")
  endif()
  include(cmake/ExportDependencySDK.cmake)
endif()
