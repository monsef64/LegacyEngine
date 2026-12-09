# Isolated migration experiment. Existing editor/player targets and release
# packaging remain unchanged; Qt is not discovered when this option is OFF.
option(LEGACY_BUILD_QT_EDITOR "Enable experimental Qt Widgets editor" OFF)
if(LEGACY_BUILD_QT_EDITOR)
  if(LEGACY_WINDOWS7)
    message(FATAL_ERROR "The Qt 6 editor prototype is not part of the Windows 7 distribution")
  endif()
  find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)
  add_executable(LegacyEngineQt
    src/editor_qt/main.cpp
    src/editor_qt/scene_view.cpp
    src/editor_qt/texture_document.cpp
    src/physics/physics.cpp
    src/rendering/mesh.cpp
    src/rendering/renderer.cpp
    src/terrain/cdlod.cpp)
  target_include_directories(LegacyEngineQt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb")
  target_compile_definitions(LegacyEngineQt PRIVATE QT_NO_KEYWORDS)
  # Qt owns presentation. SDL remains a utility dependency (timers/file codecs),
  # never a window or OpenGL-context owner in this executable.
  target_link_libraries(LegacyEngineQt PRIVATE
    Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets
    legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt
    glad legacy_levels legacy_audio legacy_material_textures legacy_models
    meshoptimizer legacy_navigation legacy_game_export)
  target_include_directories(LegacyEngineQt PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  add_dependencies(LegacyEngineQt engine_data)
  add_custom_command(TARGET LegacyEngineQt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:LegacyEngineQt>/data")
  if(MSVC)
    target_compile_options(LegacyEngineQt PRIVATE /W4)
  else()
    target_compile_options(LegacyEngineQt PRIVATE
      -Wall -Wextra -Wpedantic -Wno-missing-field-initializers)
  endif()
endif()
