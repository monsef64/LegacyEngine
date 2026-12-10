# MyGUI 3.5.5 is built from its upstream source lists rather than add_subdirectory:
# upstream raises the CMake minimum to 3.22, while this engine still supports 3.20.
# The pinned dependency sources and generated static config remain in the build tree.
if(PRECOMPILED_LIBS)
  # cmake/PrecompiledLibraries.cmake validates these SDK targets before this file
  # is included; do not fetch or compile third-party source in SDK-consumer mode.
  return()
endif()

include(FetchContent)

FetchContent_Declare(legacy_mygui
  URL https://github.com/MyGUI/mygui/archive/7d51cc8c00e7b3bc47cd0270ae65868b70572409.tar.gz
  URL_HASH SHA256=7fbfa6355c9eb67da103276e7ee224b61b405859813036741687c6e1bcc32c1b
  SOURCE_SUBDIR _legacyengine_source_only)
FetchContent_MakeAvailable(legacy_mygui)

FetchContent_Declare(legacy_mygui_pugixml
  GIT_REPOSITORY https://github.com/zeux/pugixml.git
  GIT_TAG v1.16
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR _legacyengine_source_only)
FetchContent_MakeAvailable(legacy_mygui_pugixml)

FetchContent_Declare(legacy_mygui_utf8cpp
  GIT_REPOSITORY https://github.com/nemtrif/utfcpp.git
  GIT_TAG v4.1.1
  GIT_SHALLOW TRUE
  SOURCE_SUBDIR source)
FetchContent_MakeAvailable(legacy_mygui_utf8cpp)

# MyGUI's public XML API only forward-declares pugixml. Keep its implementation
# a private link dependency so the frontend doesn't inherit pugixml headers.
add_library(legacy_mygui_pugixml STATIC
  "${legacy_mygui_pugixml_SOURCE_DIR}/src/pugixml.cpp"
  "${legacy_mygui_pugixml_SOURCE_DIR}/src/pugixml.hpp"
  "${legacy_mygui_pugixml_SOURCE_DIR}/src/pugiconfig.hpp")
target_compile_features(legacy_mygui_pugixml PUBLIC cxx_std_17)
target_include_directories(legacy_mygui_pugixml PUBLIC
  "$<BUILD_INTERFACE:${legacy_mygui_pugixml_SOURCE_DIR}/src>")

# This frontend uses MyGUI's generated font atlas, not FreeType. Generate the
# upstream config header with the static-library ABI and optional features off.
set(_mygui_config_dir "${legacy_mygui_BINARY_DIR}/generated/MyGUIEngine/include")
file(MAKE_DIRECTORY "${_mygui_config_dir}")
set(MYGUI_STATIC ON)
set(MYGUI_DONT_USE_OBSOLETE ON)
set(MYGUI_USE_FREETYPE OFF)
set(MYGUI_MSDF_FONTS OFF)
configure_file(
  "${legacy_mygui_SOURCE_DIR}/MyGUIEngine/include/MyGUI_Config.h.in"
  "${_mygui_config_dir}/MyGUI_Config.h"
  @ONLY)

include("${legacy_mygui_SOURCE_DIR}/MyGUIEngine/MyGUIEngine.list")
set(_mygui_engine_sources ${SOURCE_FILES})
set(_mygui_engine_headers ${HEADER_FILES})
list(TRANSFORM _mygui_engine_sources PREPEND "${legacy_mygui_SOURCE_DIR}/MyGUIEngine/")
list(TRANSFORM _mygui_engine_headers PREPEND "${legacy_mygui_SOURCE_DIR}/MyGUIEngine/")
unset(SOURCE_FILES)
unset(HEADER_FILES)
add_library(legacy_mygui_engine STATIC ${_mygui_engine_sources} ${_mygui_engine_headers})
target_compile_features(legacy_mygui_engine PUBLIC cxx_std_17)
target_compile_definitions(legacy_mygui_engine PRIVATE MYGUI_BUILD)
target_include_directories(legacy_mygui_engine SYSTEM PUBLIC
  "$<BUILD_INTERFACE:${legacy_mygui_SOURCE_DIR}/MyGUIEngine/include>"
  "$<BUILD_INTERFACE:${_mygui_config_dir}>")
target_include_directories(legacy_mygui_engine SYSTEM PRIVATE
  "${legacy_mygui_utf8cpp_SOURCE_DIR}/source")
target_link_libraries(legacy_mygui_engine PRIVATE legacy_mygui_pugixml)

include("${legacy_mygui_SOURCE_DIR}/Platforms/OpenGL3Platform/MyGUI.OpenGL3Platform.list")
set(_mygui_opengl3_sources ${SOURCE_FILES})
set(_mygui_opengl3_headers ${HEADER_FILES})
list(TRANSFORM _mygui_opengl3_sources PREPEND
  "${legacy_mygui_SOURCE_DIR}/Platforms/OpenGL3Platform/")
list(TRANSFORM _mygui_opengl3_headers PREPEND
  "${legacy_mygui_SOURCE_DIR}/Platforms/OpenGL3Platform/")
unset(SOURCE_FILES)
unset(HEADER_FILES)
add_library(legacy_mygui_opengl3 STATIC ${_mygui_opengl3_sources} ${_mygui_opengl3_headers})
target_compile_features(legacy_mygui_opengl3 PUBLIC cxx_std_17)
target_include_directories(legacy_mygui_opengl3 SYSTEM PUBLIC
  "$<BUILD_INTERFACE:${legacy_mygui_SOURCE_DIR}/Platforms/OpenGL3Platform/include>")
target_include_directories(legacy_mygui_opengl3 PRIVATE
  "${legacy_mygui_SOURCE_DIR}/Platforms/Utils")
target_link_libraries(legacy_mygui_opengl3 PUBLIC legacy_mygui_engine)
# The renderer owns the shared GLAD 2 dispatch table; LegacyEngine links glad
# after all static GL users so its symbols resolve without exporting a duplicate
# glad target in the dependency SDK.
# MyGUI's OpenGL3 platform expects glad 1 on Windows and a system GL header on
# Linux. Redirect both upstream include paths to the engine's already-loaded glad 2
# dispatch table, without modifying MyGUI's source tree or adding a GL link dependency.
target_include_directories(legacy_mygui_opengl3 BEFORE PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/mygui_glad_compat"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/glad/include")
