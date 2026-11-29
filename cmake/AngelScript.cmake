# Pinned upstream SDK. Generic bindings keep the same ABI on Linux and MinGW-w64.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static dependencies" FORCE)
set(AS_NO_EXCEPTIONS OFF CACHE BOOL "" FORCE)
set(AS_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(angelscript
  GIT_REPOSITORY https://github.com/codecat/angelscript-mirror.git
  GIT_TAG c81df254037524b18cd41a57805cfec76acd05bf
  SOURCE_SUBDIR sdk/angelscript/projects/cmake)
FetchContent_MakeAvailable(angelscript)
target_compile_definitions(angelscript PUBLIC AS_MAX_PORTABILITY)
add_library(legacy_scripting STATIC
  src/scripting/angel_runtime.cpp
  ${angelscript_SOURCE_DIR}/sdk/add_on/scriptstdstring/scriptstdstring.cpp
  ${angelscript_SOURCE_DIR}/sdk/add_on/scriptarray/scriptarray.cpp)
target_include_directories(legacy_scripting PUBLIC src PRIVATE
  ${angelscript_SOURCE_DIR}/sdk/add_on/scriptstdstring
  ${angelscript_SOURCE_DIR}/sdk/add_on/scriptarray)
target_link_libraries(legacy_scripting PUBLIC angelscript legacy_json)

# Compile-only editor diagnostics using exactly the runtime's native bindings.
add_executable(LegacyScriptCheck src/scripting/angel_check.cpp)
target_link_libraries(LegacyScriptCheck PRIVATE legacy_scripting)
