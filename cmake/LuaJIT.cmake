# Build a pinned, statically linked LuaJIT; no external runtime DLL is required.
if(PRECOMPILED_LIBS)
  set(_luajit_src "${_sdk_root}/luajit")
  if(NOT EXISTS "${_luajit_src}/libluajit.a" OR NOT EXISTS "${_luajit_src}/luajit.h")
    message(FATAL_ERROR "Dependency SDK lacks LuaJIT; use the v5 SDK or PRECOMPILED_LIBS=OFF")
  endif()
else()
  include(FetchContent)
  FetchContent_Declare(legacy_luajit_source
    URL https://codeload.github.com/LuaJIT/LuaJIT/tar.gz/b82d612fe6d4d9901e63cb9fb9d7ddd201b03180
    URL_HASH SHA256=f3d3ac2702e8fac5e7db30d8ac8092e5180113f769d6f5ae0ac88d1f79c2ae9e)
  FetchContent_MakeAvailable(legacy_luajit_source)
  find_program(LEGACY_LUAJIT_MAKE NAMES gmake make mingw32-make REQUIRED)
  if(CMAKE_CROSSCOMPILING OR MSVC)
    message(FATAL_ERROR "The LuaJIT source build currently requires a native GCC/Clang or MinGW toolchain")
  endif()
  set(_luajit_src "${legacy_luajit_source_SOURCE_DIR}/src")
  set(_luajit_flags "-fPIC")
  if(LEGACY_WINDOWS7)
    string(APPEND _luajit_flags " -DWINVER=0x0601 -D_WIN32_WINNT=0x0601")
  endif()
  add_custom_command(OUTPUT "${_luajit_src}/libluajit.a"
    BYPRODUCTS "${_luajit_src}/luajit.h"
    COMMAND "${LEGACY_LUAJIT_MAKE}" -C "${_luajit_src}"
      "CC=${CMAKE_C_COMPILER}" "HOST_CC=${CMAKE_C_COMPILER}"
      "BUILDMODE=static" "XCFLAGS=${_luajit_flags}"
      libluajit.a
    COMMENT "Building pinned static LuaJIT" VERBATIM)
  add_custom_target(legacy_luajit_build DEPENDS "${_luajit_src}/libluajit.a")
endif()
add_library(legacy_luajit STATIC IMPORTED GLOBAL)
set_target_properties(legacy_luajit PROPERTIES
  IMPORTED_LOCATION "${_luajit_src}/libluajit.a"
  INTERFACE_INCLUDE_DIRECTORIES "${_luajit_src}")
if(NOT PRECOMPILED_LIBS)
  add_dependencies(legacy_luajit legacy_luajit_build)
endif()
if(UNIX)
  set_property(TARGET legacy_luajit PROPERTY INTERFACE_LINK_LIBRARIES "${CMAKE_DL_LIBS};m")
endif()
add_library(legacy_scripting STATIC
  src/scripting/lua_runtime.cpp src/scripting/lua_vm.cpp
  src/scripting/lua_scene.cpp src/scripting/lua_events.cpp
  src/scripting/lua_input.cpp src/scripting/lua_levels.cpp
  src/scripting/lua_platform.cpp)
target_include_directories(legacy_scripting PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(legacy_scripting PUBLIC legacy_luajit legacy_json SDL3::SDL3 glad Threads::Threads)
add_executable(LegacyScriptCheck src/scripting/lua_check.cpp)
target_link_libraries(LegacyScriptCheck PRIVATE legacy_scripting)
