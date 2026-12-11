# CEGUI is compiled into the editor as a runtime-selectable alternative to the
# default ImGui frontend. Keep its old C++03-era source isolated as a subproject
# and use the engine's existing GLAD loader through a narrow Epoxy-compatible
# header shim; no system CEGUI, OpenGL loader, or development package is required.

get_filename_component(LEGACY_ENGINE_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

set(LEGACY_CEGUI_STATIC_TARGETS
  CEGUIBase-0_Static
  CEGUIOpenGLRenderer-0_Static
  CEGUIRapidXMLParser_Static
  CEGUISTBImageCodec_Static
  CEGUICoreWindowRendererSet_Static)

set(LEGACY_CEGUI_RUNTIME_INCLUDE_DIRS
  "${LEGACY_ENGINE_ROOT}/src/ui/cegui_epoxy"
  "${LEGACY_ENGINE_ROOT}/third_party/glad/include")

if(PRECOMPILED_LIBS)
  foreach(_target IN LISTS LEGACY_CEGUI_STATIC_TARGETS)
    if(NOT TARGET ${_target})
      message(FATAL_ERROR "The dependency SDK is missing CEGUI target ${_target}")
    endif()
    get_target_property(_imported ${_target} IMPORTED)
    if(NOT _imported)
      message(FATAL_ERROR "SDK target ${_target} is not an imported binary")
    endif()
  endforeach()
  set(_cegui_source "${_sdk_root}/_deps/cegui-src")
  set(_cegui_binary "${_sdk_root}/_deps/cegui-build")
  if(NOT EXISTS "${_cegui_source}/cegui/include/CEGUI/RendererModules/OpenGL/GL3Renderer.h" OR
     NOT EXISTS "${_cegui_binary}/cegui/include/CEGUI/Config.h")
    message(FATAL_ERROR "The dependency SDK is missing CEGUI public/generated headers")
  endif()
else()
  cmake_policy(PUSH)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()

  FetchContent_Declare(glm
    URL https://codeload.github.com/g-truc/glm/tar.gz/refs/tags/1.0.1
    URL_HASH SHA256=9f3174561fd26904b23f0db5e560971cbf9b3cbda0b280f04d5c379d03bf234c
    SOURCE_SUBDIR _legacyengine_headers_only)
  FetchContent_MakeAvailable(glm)

  FetchContent_Declare(rapidxml
    URL https://codeload.github.com/discord/rapidxml/tar.gz/2ae4b2888165a393dfb6382168825fddf00c27b9
    URL_HASH SHA256=1d2b220dce31f6fbbd363882c1c5dc7f6b91b7dc2206636e19e10941a043f4f9
    SOURCE_SUBDIR _legacyengine_headers_only)
  FetchContent_MakeAvailable(rapidxml)

  FetchContent_Declare(cegui
    URL https://codeload.github.com/cegui/cegui/tar.gz/refs/tags/v0-8-7
    URL_HASH SHA256=7be289d2d8562e7d20bd155d087d6ccb0ba62f7e99cc25d20684b8edf2ba15cd
    SOURCE_SUBDIR _legacyengine_fetch_only)
  FetchContent_MakeAvailable(cegui)
  cmake_policy(POP)
  set(_cegui_source "${cegui_SOURCE_DIR}")
  set(_cegui_binary "${cegui_BINARY_DIR}")
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${LEGACY_ENGINE_ROOT}/scripts/patch_cegui.py" "${cegui_SOURCE_DIR}"
    RESULT_VARIABLE _cegui_patch_result
    OUTPUT_VARIABLE _cegui_patch_output
    ERROR_VARIABLE _cegui_patch_error)
  if(NOT _cegui_patch_result EQUAL 0)
    message(FATAL_ERROR "Could not apply the pinned CEGUI compatibility patch:\n${_cegui_patch_output}${_cegui_patch_error}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${LEGACY_ENGINE_ROOT}/scripts/patch_cegui.py")

  set(GLM_H_PATH "${glm_SOURCE_DIR}" CACHE PATH "CEGUI GLM headers" FORCE)
  set(RAPIDXML_H_PATH "${rapidxml_SOURCE_DIR}" CACHE PATH "CEGUI RapidXML headers" FORCE)
  set(EPOXY_H_PATH "${LEGACY_ENGINE_ROOT}/src/ui/cegui_epoxy" CACHE PATH "GLAD-backed Epoxy compatibility headers" FORCE)

  set(CEGUI_BUILD_STATIC_CONFIGURATION ON CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_STATIC_FACTORY_MODULE ON CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_SHARED_LIBS_WITH_STATIC_DEPENDENCIES OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_OPENGL OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_OPENGL3 ON CACHE BOOL "" FORCE)
  set(CEGUI_USE_EPOXY ON CACHE BOOL "" FORCE)
  set(CEGUI_USE_GLEW OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_OGRE OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_IRRLICHT OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_DIRECTFB OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_DIRECT3D9 OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_DIRECT3D10 OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_DIRECT3D11 OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_NULL OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_RENDERER_OPENGLES OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_XMLPARSER_EXPAT OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_XMLPARSER_XERCES OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_XMLPARSER_LIBXML2 OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_XMLPARSER_RAPIDXML ON CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_XMLPARSER_TINYXML OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_SILLY OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_DEVIL OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_FREEIMAGE OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_CORONA OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_STB ON CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_TGA OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_PVR OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_IMAGECODEC_SDL2 OFF CACHE BOOL "" FORCE)
  set(CEGUI_STATIC_XMLPARSER_MODULE CEGUIRapidXMLParser CACHE STRING "" FORCE)
  set(CEGUI_STATIC_IMAGECODEC_MODULE CEGUISTBImageCodec CACHE STRING "" FORCE)
  set(CEGUI_HAS_FREETYPE OFF CACHE BOOL "" FORCE)
  set(CEGUI_HAS_PCRE_REGEX OFF CACHE BOOL "" FORCE)
  set(CEGUI_HAS_MINIZIP_RESOURCE_PROVIDER OFF CACHE BOOL "" FORCE)
  set(CEGUI_HAS_DEFAULT_LOGGER ON CACHE BOOL "" FORCE)
  set(CEGUI_USE_FRIBIDI OFF CACHE BOOL "" FORCE)
  set(CEGUI_USE_MINIBIDI OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_LUA_MODULE OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_LUA_GENERATOR OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_PYTHON_MODULES OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_PERFORMANCE_TESTS OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_DATAFILES_TEST OFF CACHE BOOL "" FORCE)
  set(CEGUI_SAMPLES_ENABLED OFF CACHE BOOL "" FORCE)
  set(CEGUI_BUILD_APPLICATION_TEMPLATES OFF CACHE BOOL "" FORCE)

  add_subdirectory("${cegui_SOURCE_DIR}" "${cegui_BINARY_DIR}")

  foreach(_target IN LISTS LEGACY_CEGUI_STATIC_TARGETS)
    if(NOT TARGET ${_target})
      message(FATAL_ERROR "CEGUI 0.8.7 did not define required target ${_target}")
    endif()
    target_include_directories(${_target} PUBLIC
      "${cegui_SOURCE_DIR}/cegui/include"
      "${cegui_BINARY_DIR}/cegui/include")
  endforeach()
  target_include_directories(CEGUIOpenGLRenderer-0_Static SYSTEM PRIVATE "${glm_SOURCE_DIR}")
  target_include_directories(CEGUIRapidXMLParser_Static SYSTEM PRIVATE "${rapidxml_SOURCE_DIR}")
  # The bundled CEGUI 0.8.7 stb_image is a second implementation of the same
  # global stbi_* symbols used by the engine's newer stb_image. Keep the codec
  # API, but compile its bundled translation unit as declarations only; the
  # engine's existing thumbnail library supplies the implementation at link time.
  target_compile_definitions(CEGUISTBImageCodec_Static PRIVATE STBI_HEADER_FILE_ONLY)
  target_include_directories(CEGUIOpenGLRenderer-0_Static SYSTEM PRIVATE
    "${LEGACY_ENGINE_ROOT}/src/ui/cegui_epoxy"
    "${LEGACY_ENGINE_ROOT}/third_party/glad/include")
endif()

# Define this only after CEGUI's static targets have been created/imported so
# CMake records target dependencies rather than treating them as -l names.
add_library(legacy_cegui INTERFACE)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
  # CEGUI's static core calls factory hooks implemented by separately archived
  # renderer/parser/codec modules. GNU/MinGW linkers need an archive rescan group
  # so those hooks and the core's module calls resolve independent of order.
  string(JOIN "," _legacy_cegui_link_group ${LEGACY_CEGUI_STATIC_TARGETS})
  target_link_libraries(legacy_cegui INTERFACE
    "$<LINK_GROUP:RESCAN,${_legacy_cegui_link_group}>")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND (UNIX OR MINGW))
  # LINK_GROUP was introduced in CMake 3.24. Keep the same ordering semantics on
  # the project's older supported CMake versions using GNU ld's group flags.
  target_link_libraries(legacy_cegui INTERFACE
    "-Wl,--start-group" ${LEGACY_CEGUI_STATIC_TARGETS} "-Wl,--end-group")
else()
  target_link_libraries(legacy_cegui INTERFACE ${LEGACY_CEGUI_STATIC_TARGETS})
endif()
target_compile_definitions(legacy_cegui INTERFACE
  CEGUI_STATIC
  CEGUI_BUILD_STATIC_FACTORY_MODULE)
target_include_directories(legacy_cegui INTERFACE
  "${_cegui_source}/cegui/include"
  "${_cegui_binary}/cegui/include")
