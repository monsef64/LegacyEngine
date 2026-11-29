# Pinned official Luau VM/compiler. Do not build CLI tools or test targets.
set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
FetchContent_Declare(luau
  GIT_REPOSITORY https://github.com/luau-lang/luau.git
  GIT_TAG 97b2f4bf9cd935bed666f3e643a3b749b4d22f38)
FetchContent_MakeAvailable(luau)
add_library(legacy_scripting STATIC
  src/scripting/luau_runtime.cpp src/scripting/luau_vm.cpp
  src/scripting/luau_scene.cpp src/scripting/luau_events.cpp
  src/scripting/luau_input.cpp src/scripting/luau_levels.cpp
  src/scripting/luau_platform.cpp)
target_include_directories(legacy_scripting PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(legacy_scripting PUBLIC Luau.VM Luau.Compiler legacy_json SDL3::SDL3 glad)
add_executable(LegacyScriptCheck src/scripting/luau_check.cpp)
target_link_libraries(LegacyScriptCheck PRIVATE legacy_scripting)
