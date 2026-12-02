if(NOT TARGET Luau.VM OR NOT TARGET Luau.Compiler)
  include("${CMAKE_CURRENT_LIST_DIR}/LuauPrebuilt.cmake")
endif()
add_library(legacy_scripting STATIC
  src/scripting/luau_runtime.cpp src/scripting/luau_vm.cpp
  src/scripting/luau_scene.cpp src/scripting/luau_events.cpp
  src/scripting/luau_input.cpp src/scripting/luau_levels.cpp
  src/scripting/luau_platform.cpp)
target_include_directories(legacy_scripting PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(legacy_scripting PUBLIC Luau.VM Luau.Compiler legacy_json SDL3::SDL3 glad Threads::Threads)
add_executable(LegacyScriptCheck src/scripting/luau_check.cpp)
target_link_libraries(LegacyScriptCheck PRIVATE legacy_scripting)
