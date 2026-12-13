# Opt-in manually invoked checks; no CTest registration or default build cost.
add_executable(legacy_validate_canvas_ui EXCLUDE_FROM_ALL tests/canvas_ui.cpp)
target_include_directories(legacy_validate_canvas_ui PRIVATE src)
if(MSVC)
  target_compile_options(legacy_validate_canvas_ui PRIVATE /UNDEBUG)
else()
  target_compile_options(legacy_validate_canvas_ui PRIVATE -UNDEBUG)
endif()
target_link_libraries(legacy_validate_canvas_ui PRIVATE
  legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt
  legacy_imgui legacy_rmlui legacy_levels legacy_audio legacy_material_textures legacy_models
  meshoptimizer legacy_navigation glad legacy_game_export Threads::Threads)
add_custom_target(legacy_canvas_ui_validation
  COMMAND $<TARGET_FILE:legacy_validate_canvas_ui>
  DEPENDS legacy_validate_canvas_ui
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL)

add_executable(legacy_validate_asset_trash EXCLUDE_FROM_ALL tests/asset_trash.cpp)
target_include_directories(legacy_validate_asset_trash PRIVATE src)
if(MSVC)
  target_compile_options(legacy_validate_asset_trash PRIVATE /UNDEBUG)
else()
  target_compile_options(legacy_validate_asset_trash PRIVATE -UNDEBUG)
endif()
target_link_libraries(legacy_validate_asset_trash PRIVATE
  legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt
  legacy_imgui legacy_rmlui legacy_levels legacy_audio legacy_material_textures legacy_models
  meshoptimizer legacy_navigation glad legacy_game_export Threads::Threads)
add_custom_target(legacy_asset_trash_validation
  COMMAND $<TARGET_FILE:legacy_validate_asset_trash>
  DEPENDS legacy_validate_asset_trash
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL)

# Optional GL integration check for RmlUi's patched framebuffer presentation.
# This executable is built only when explicitly requested and is not part of the
# CPU validation aggregate because it needs a working OpenGL context.
add_executable(legacy_validate_canvas_ui_gl EXCLUDE_FROM_ALL tests/canvas_ui_render_gl.cpp)
target_link_libraries(legacy_validate_canvas_ui_gl PRIVATE legacy_rmlui)

add_executable(legacy_validate_terrain_editor EXCLUDE_FROM_ALL tests/terrain_editor.cpp)
target_include_directories(legacy_validate_terrain_editor PRIVATE src)
if(MSVC)
  target_compile_options(legacy_validate_terrain_editor PRIVATE /UNDEBUG)
else()
  target_compile_options(legacy_validate_terrain_editor PRIVATE -UNDEBUG)
endif()
target_link_libraries(legacy_validate_terrain_editor PRIVATE
  legacy_gl_resources legacy_low_memory legacy_scripting SDL3::SDL3 Jolt
  legacy_imgui legacy_levels legacy_audio legacy_material_textures legacy_models
  meshoptimizer legacy_navigation glad legacy_game_export Threads::Threads)
add_custom_target(legacy_terrain_editor_validation
  COMMAND $<TARGET_FILE:legacy_validate_terrain_editor>
  DEPENDS legacy_validate_terrain_editor
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL)

add_executable(legacy_validate_editor_camera_settings EXCLUDE_FROM_ALL
  tests/editor_camera_settings.cpp)
target_include_directories(legacy_validate_editor_camera_settings PRIVATE src)
if(MSVC)
  target_compile_options(legacy_validate_editor_camera_settings PRIVATE /UNDEBUG)
else()
  target_compile_options(legacy_validate_editor_camera_settings PRIVATE -UNDEBUG)
endif()
target_link_libraries(legacy_validate_editor_camera_settings PRIVATE
  legacy_json legacy_models legacy_low_memory SDL3::SDL3)
add_custom_target(legacy_editor_camera_settings_validation
  COMMAND $<TARGET_FILE:legacy_validate_editor_camera_settings>
  DEPENDS legacy_validate_editor_camera_settings
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL)

foreach(check chunked-upload buffer-upload texture-upload path-validation allocator-pressure)
  string(REPLACE "-" "_" target "legacy_validate_${check}")
  add_executable(${target} EXCLUDE_FROM_ALL docs/manual/${check}.cpp)
  target_link_libraries(${target} PRIVATE legacy_low_memory glad Threads::Threads)
endforeach()
add_executable(legacy_validate_physics EXCLUDE_FROM_ALL
  docs/manual/physics-runtime.cpp src/physics/physics.cpp src/rendering/mesh.cpp)
target_link_libraries(legacy_validate_physics PRIVATE legacy_low_memory SDL3::SDL3
  Jolt glad legacy_models meshoptimizer Threads::Threads)
add_executable(legacy_validate_physics_oom EXCLUDE_FROM_ALL
  docs/manual/physics-oom.cpp src/physics/physics.cpp src/rendering/mesh.cpp)
target_compile_definitions(legacy_validate_physics_oom PRIVATE LEGACY_PHYSICS_FAULT_INJECTION=1)
target_link_libraries(legacy_validate_physics_oom PRIVATE legacy_low_memory SDL3::SDL3
  Jolt glad legacy_models meshoptimizer Threads::Threads)
add_executable(legacy_validate_vfs EXCLUDE_FROM_ALL docs/manual/package-streaming.cpp)
target_include_directories(legacy_validate_vfs PRIVATE third_party/monocypher)
target_link_libraries(legacy_validate_vfs PRIVATE legacy_game_export SDL3::SDL3
  glad libzstd_static legacy_lz4 Threads::Threads)
add_executable(legacy_validate_export EXCLUDE_FROM_ALL docs/manual/export-runtime.cpp)
target_link_libraries(legacy_validate_export PRIVATE
  legacy_game_export legacy_levels SDL3::SDL3 glad)
add_custom_target(legacy_cpu_validation
  COMMAND $<TARGET_FILE:legacy_validate_canvas_ui>
  COMMAND $<TARGET_FILE:legacy_validate_asset_trash>
  COMMAND $<TARGET_FILE:legacy_validate_chunked_upload>
  COMMAND $<TARGET_FILE:legacy_validate_buffer_upload>
  COMMAND $<TARGET_FILE:legacy_validate_texture_upload>
  COMMAND $<TARGET_FILE:legacy_validate_path_validation>
  COMMAND $<TARGET_FILE:legacy_validate_allocator_pressure>
  COMMAND $<TARGET_FILE:legacy_validate_physics>
  COMMAND $<TARGET_FILE:legacy_validate_physics_oom>
  COMMAND $<TARGET_FILE:legacy_validate_vfs>
  COMMAND $<TARGET_FILE:legacy_validate_export> $<TARGET_FILE:LegacyPlayer> "${CMAKE_SOURCE_DIR}/data"
  COMMAND "${CMAKE_SOURCE_DIR}/.cache/export-runtime-manual/Output/ExportProbe${CMAKE_EXECUTABLE_SUFFIX}" --validate-package
  DEPENDS legacy_validate_canvas_ui legacy_validate_asset_trash
    legacy_validate_chunked_upload legacy_validate_buffer_upload
    legacy_validate_texture_upload legacy_validate_path_validation
    legacy_validate_allocator_pressure legacy_validate_physics legacy_validate_physics_oom legacy_validate_vfs
    legacy_validate_export LegacyPlayer
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  USES_TERMINAL)
