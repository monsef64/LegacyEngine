# Binary-only SDK import. Source compilation belongs to luau-libraries.yml,
# never to a normal editor/player build. Packages include matching public headers.
set(LEGACY_LUAU_ROOT "" CACHE PATH "Extracted prebuilt Luau SDK (offline/custom GCC package)")
set(LEGACY_LUAU_PLATFORM "" CACHE STRING "Prebuilt Luau platform override for cross-compilation")
set(_luau_revision "97b2f4bf9cd935bed666f3e643a3b749b4d22f38")
set(_luau_tag "luau-prebuilt-97b2f4bf-v1")
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _luau_processor)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT _luau_processor MATCHES "^(x86_64|amd64)$")
  message(FATAL_ERROR "Prebuilt Luau currently supports x86_64 only")
endif()
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  message(FATAL_ERROR "Prebuilt Luau requires GCC/MinGW-w64, not ${CMAKE_CXX_COMPILER_ID}")
endif()
if(LEGACY_LUAU_PLATFORM)
  set(_luau_platform "${LEGACY_LUAU_PLATFORM}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_luau_platform linux-x86_64-gnu)
elseif(WIN32 AND MINGW)
  if(LEGACY_WINDOWS7 OR "$ENV{MSYSTEM}" STREQUAL "MINGW64")
    set(_luau_platform windows-x86_64-msvcrt)
  elseif("$ENV{MSYSTEM}" STREQUAL "UCRT64")
    set(_luau_platform windows-x86_64-ucrt)
  else()
    message(FATAL_ERROR "Specify LEGACY_LUAU_PLATFORM for a cross-compiled MinGW CRT (ucrt or msvcrt)")
  endif()
else()
  message(FATAL_ERROR "No prebuilt Luau SDK for ${CMAKE_SYSTEM_NAME}")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(NOT _luau_platform STREQUAL "linux-x86_64-gnu")
    message(FATAL_ERROR "Luau SDK platform does not match Linux")
  endif()
elseif(WIN32 AND MINGW)
  if(NOT _luau_platform MATCHES "^windows-x86_64-(ucrt|msvcrt)$")
    message(FATAL_ERROR "Luau SDK platform does not match MinGW-w64")
  endif()
  if(("$ENV{MSYSTEM}" STREQUAL "MINGW64" AND NOT _luau_platform STREQUAL "windows-x86_64-msvcrt") OR
     ("$ENV{MSYSTEM}" STREQUAL "UCRT64" AND NOT _luau_platform STREQUAL "windows-x86_64-ucrt"))
    message(FATAL_ERROR "Luau SDK CRT does not match the active MSYS2 toolchain")
  endif()
  if(LEGACY_WINDOWS7 AND NOT _luau_platform STREQUAL "windows-x86_64-msvcrt")
    message(FATAL_ERROR "Windows 7 requires the MSVCRT Luau SDK")
  endif()
else()
  message(FATAL_ERROR "Unsupported prebuilt Luau target")
endif()

if(LEGACY_LUAU_ROOT)
  get_filename_component(_luau_root "${LEGACY_LUAU_ROOT}" ABSOLUTE)
else()
  file(READ "${CMAKE_CURRENT_LIST_DIR}/luau-packages.json" _luau_packages)
  string(JSON _luau_hash GET "${_luau_packages}" "${_luau_platform}" sha256)
  include(FetchContent)
  set(_luau_timestamp)
  if(NOT CMAKE_VERSION VERSION_LESS 3.24)
    set(_luau_timestamp DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  endif()
  FetchContent_Declare(legacy_luau_sdk
    URL "https://github.com/monsef64/LegacyEngine/releases/download/${_luau_tag}/luau-${_luau_platform}.tar.gz"
    URL_HASH "SHA256=${_luau_hash}"
    ${_luau_timestamp})
  FetchContent_MakeAvailable(legacy_luau_sdk)
  set(_luau_root "${legacy_luau_sdk_SOURCE_DIR}")
endif()
if(NOT EXISTS "${_luau_root}/manifest.json")
  message(FATAL_ERROR "Invalid Luau SDK: missing ${_luau_root}/manifest.json")
endif()
file(READ "${_luau_root}/manifest.json" _luau_manifest)
foreach(_field revision platform compiler_id compiler_major package_version extern_c vector_size vector_double cxx_standard)
  string(JSON _luau_sdk_${_field} GET "${_luau_manifest}" "${_field}")
endforeach()
string(REGEX MATCH "^[0-9]+" _luau_compiler_major "${CMAKE_CXX_COMPILER_VERSION}")
if(NOT _luau_sdk_revision STREQUAL "${_luau_revision}" OR
   NOT _luau_sdk_platform STREQUAL "${_luau_platform}" OR
   NOT _luau_sdk_compiler_id STREQUAL "GNU")
  message(FATAL_ERROR
    "Incompatible Luau SDK: expected ${_luau_revision}, ${_luau_platform}, GCC ${_luau_compiler_major}; "
    "package has ${_luau_sdk_revision}, ${_luau_sdk_platform}, ${_luau_sdk_compiler_id} ${_luau_sdk_compiler_major}. "
    "Use a matching precompiled LEGACY_LUAU_ROOT or rebuild the standalone SDK package.")
endif()
# GCC's Linux libstdc++ ABI supports linking libraries built by older GCC
# with newer consumers. Exact-major matching rejected valid GCC 16 / SDK 13
# builds. Do not extend that policy to unverified MinGW runtime combinations.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(_luau_compiler_major LESS _luau_sdk_compiler_major)
    message(FATAL_ERROR "Luau SDK requires GCC ${_luau_sdk_compiler_major} or newer on Linux")
  endif()
elseif(NOT _luau_sdk_compiler_major STREQUAL "${_luau_compiler_major}")
  message(FATAL_ERROR "MinGW Luau SDK requires matching GCC major ${_luau_sdk_compiler_major}; current compiler is ${_luau_compiler_major}")
endif()
if(NOT _luau_sdk_package_version EQUAL 1 OR _luau_sdk_extern_c OR
   NOT _luau_sdk_vector_size EQUAL 3 OR _luau_sdk_vector_double OR NOT _luau_sdk_cxx_standard EQUAL 17)
  message(FATAL_ERROR "Incompatible Luau SDK compile-time ABI settings")
endif()
foreach(_header lua.h lualib.h Luau/Compiler.h)
  if(NOT EXISTS "${_luau_root}/include/${_header}")
    message(FATAL_ERROR "Invalid Luau SDK: missing header ${_header}")
  endif()
endforeach()
foreach(_library Common Ast Bytecode Compiler VM)
  set(_archive "${_luau_root}/lib/libLuau.${_library}.a")
  if(NOT EXISTS "${_archive}")
    message(FATAL_ERROR "Invalid Luau SDK: missing ${_archive}")
  endif()
  add_library(Luau.${_library} STATIC IMPORTED GLOBAL)
  set_target_properties(Luau.${_library} PROPERTIES
    IMPORTED_LOCATION "${_archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${_luau_root}/include"
    INTERFACE_COMPILE_FEATURES cxx_std_17)
endforeach()
set_target_properties(Luau.Ast Luau.Bytecode Luau.VM PROPERTIES INTERFACE_LINK_LIBRARIES Luau.Common)
set_target_properties(Luau.Compiler PROPERTIES INTERFACE_LINK_LIBRARIES "Luau.Ast;Luau.Bytecode")
# Configure-time compilation/linking only: no execution and no project test
# target. Use real compiler/VM symbols to catch libstdc++, ABI or archive issues.
function(_legacy_luau_check_link)
  include(CheckCXXSourceCompiles)
  include(CMakePushCheckState)
  cmake_push_check_state(RESET)
  set(CMAKE_REQUIRED_LIBRARIES Luau.Compiler Luau.VM)
  set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
  # Recheck on SDK/compiler/flag changes, including local-root replacement.
  unset(LEGACY_LUAU_LINK_COMPATIBLE CACHE)
  check_cxx_source_compiles([=[
    #include <Luau/Compiler.h>
    #include <lua.h>
    #include <lualib.h>
    int main() {
      auto bytecode = Luau::compile("return 42");
      lua_State* state = luaL_newstate();
      if (!state) return 1;
      int result = luau_load(state, "abi", bytecode.data(), bytecode.size(), 0);
      lua_close(state);
      return result;
    }
  ]=] LEGACY_LUAU_LINK_COMPATIBLE)
  cmake_pop_check_state()
  if(NOT LEGACY_LUAU_LINK_COMPATIBLE)
    message(FATAL_ERROR
      "The prebuilt Luau SDK cannot link with this compiler/runtime and flags. "
      "See CMake's configure log for the linker error. Use a compatible libstdc++/CRT "
      "or a matching precompiled LEGACY_LUAU_ROOT; Luau will not be compiled from source.")
  endif()
endfunction()
_legacy_luau_check_link()

# Used by the license collector, including LEGACY_LUAU_ROOT overrides.
file(WRITE "${CMAKE_BINARY_DIR}/luau-sdk-root.txt" "${_luau_root}\n")
message(STATUS "Using prebuilt Luau SDK: ${_luau_platform} (${_luau_root})")
