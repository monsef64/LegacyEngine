# A binary SDK is trusted build input, just like a CMake toolchain file.
set(PRECOMPILED_LIBS_ROOT "" CACHE PATH "Extracted LegacyEngine dependency SDK")
set(PRECOMPILED_LIBS_URL "" CACHE STRING "Optional dependency SDK archive URL")
set(PRECOMPILED_LIBS_SHA256 "" CACHE STRING "Required SHA256 for downloaded dependency SDK")
if(NOT PRECOMPILED_LIBS_ROOT)
  if(NOT PRECOMPILED_LIBS_URL)
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _processor)
    if(NOT _processor MATCHES "^(x86_64|amd64)$" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
      message(FATAL_ERROR "Automatic dependency SDKs currently support x86_64 only")
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
      set(_platform linux-x86_64-gnu)
    elseif(MINGW AND (LEGACY_WINDOWS7 OR "$ENV{MSYSTEM}" STREQUAL "MINGW64"))
      set(_platform windows-x86_64-msvcrt)
    elseif(MINGW AND "$ENV{MSYSTEM}" STREQUAL "UCRT64")
      set(_platform windows-x86_64-ucrt)
    else()
      message(FATAL_ERROR "No automatic SDK for this toolchain; use Linux GCC or MSYS2 UCRT64/MINGW64")
    endif()
    set(_tag dependencies-v5)
    file(READ "${CMAKE_CURRENT_LIST_DIR}/dependency-packages-v5.json" _packages)
    string(JSON _hash ERROR_VARIABLE _error GET "${_packages}" "${_platform}" sha256)
    if(_error)
      # The immutable release publishes all three packages and checksums together.
      # A checked-in digest takes precedence once recorded; first publication can
      # bootstrap directly from the publisher's HTTPS checksum asset.
      set(_checksums "${CMAKE_BINARY_DIR}/dependency-SHA256SUMS.txt")
      file(DOWNLOAD "https://github.com/monsef64/LegacyEngine/releases/download/${_tag}/SHA256SUMS.txt"
        "${_checksums}" TLS_VERIFY ON STATUS _checksum_status)
      list(GET _checksum_status 0 _checksum_code)
      if(NOT _checksum_code EQUAL 0)
        message(FATAL_ERROR
          "Cannot download ${_tag}/SHA256SUMS.txt (${_checksum_status}). "
          "Automatic prebuilt dependencies require a successfully published ${_tag} release; "
          "a failed SDK workflow does not publish it. Check "
          "https://github.com/monsef64/LegacyEngine/actions/workflows/dependency-libraries.yml . "
          "For an existing local SDK, set PRECOMPILED_LIBS_ROOT to its extracted directory.")
      endif()
      file(STRINGS "${_checksums}" _checksum_lines)
      set(_hash "")
      foreach(_line IN LISTS _checksum_lines)
        if(_line MATCHES "^([0-9a-fA-F]+)  dependencies-${_platform}\\.tar\\.gz$")
          set(_hash "${CMAKE_MATCH_1}")
        endif()
      endforeach()
      if(NOT _hash)
        message(FATAL_ERROR "Release checksum list has no package for ${_platform}")
      endif()
    endif()
    set(PRECOMPILED_LIBS_URL "https://github.com/monsef64/LegacyEngine/releases/download/${_tag}/dependencies-${_platform}.tar.gz")
    set(PRECOMPILED_LIBS_SHA256 "${_hash}")
  endif()
  if(NOT PRECOMPILED_LIBS_SHA256 MATCHES "^[0-9a-fA-F]+$")
    message(FATAL_ERROR "PRECOMPILED_LIBS_SHA256 must be a 64-digit SHA256")
  endif()
  string(LENGTH "${PRECOMPILED_LIBS_SHA256}" _sdk_hash_length)
  if(NOT _sdk_hash_length EQUAL 64)
    message(FATAL_ERROR "PRECOMPILED_LIBS_SHA256 must be a 64-digit SHA256")
  endif()
  include(FetchContent)
  # SOURCE_SUBDIR deliberately does not exist: never configure/build archive sources.
  FetchContent_Declare(legacy_binary_dependencies
    URL "${PRECOMPILED_LIBS_URL}"
    URL_HASH "SHA256=${PRECOMPILED_LIBS_SHA256}"
    SOURCE_SUBDIR _binary_sdk_no_source_build)
  FetchContent_MakeAvailable(legacy_binary_dependencies)
  set(_sdk_root "${legacy_binary_dependencies_SOURCE_DIR}")
else()
  get_filename_component(_sdk_root "${PRECOMPILED_LIBS_ROOT}" ABSOLUTE)
endif()
if(NOT EXISTS "${_sdk_root}/LegacyDependenciesConfig.cmake")
  message(FATAL_ERROR "Missing ${_sdk_root}/LegacyDependenciesConfig.cmake; this must be a dependency SDK, not an engine release archive")
endif()
# Metadata is separate from target definitions, so ABI checks run before imports.
if(NOT EXISTS "${_sdk_root}/LegacyDependenciesVersion.cmake")
  message(FATAL_ERROR "SDK is missing LegacyDependenciesVersion.cmake")
endif()
include("${_sdk_root}/LegacyDependenciesVersion.cmake")
if(NOT DEFINED LEGACY_SDK_JOLT_MEMORY_REVISION OR NOT LEGACY_SDK_JOLT_MEMORY_REVISION EQUAL 2)
  message(FATAL_ERROR "SDK lacks Jolt memory fork revision 2; rebuild the dependency SDK from this source tree (or use PRECOMPILED_LIBS=OFF)")
endif()
if(NOT DEFINED LEGACY_SDK_LUAJIT_REVISION OR NOT LEGACY_SDK_LUAJIT_REVISION EQUAL 1)
  message(FATAL_ERROR "SDK lacks LuaJIT revision 1; use the v5 SDK or PRECOMPILED_LIBS=OFF")
endif()
string(REGEX MATCH "^[0-9]+" _sdk_compiler_major "${CMAKE_CXX_COMPILER_VERSION}")
foreach(_pair IN ITEMS
    "FORMAT;1"
    "SYSTEM;${CMAKE_SYSTEM_NAME}"
    "PROCESSOR;${CMAKE_SYSTEM_PROCESSOR}"
    "POINTER_SIZE;${CMAKE_SIZEOF_VOID_P}"
    "COMPILER;${CMAKE_CXX_COMPILER_ID}"
    "COMPILER_MAJOR;${_sdk_compiler_major}"
    "WINDOWS7;${LEGACY_WINDOWS7}")
  list(GET _pair 0 _key)
  list(GET _pair 1 _expected)
  # The MSVCRT package targets Windows 7 and is also valid for newer Windows.
  if(_key STREQUAL "WINDOWS7" AND WIN32 AND NOT LEGACY_WINDOWS7 AND LEGACY_SDK_WINDOWS7)
    continue()
  endif()
  if(_key STREQUAL "COMPILER_MAJOR" AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
     NOT _expected LESS LEGACY_SDK_COMPILER_MAJOR)
    continue()
  endif()
  if(NOT "${LEGACY_SDK_${_key}}" STREQUAL "${_expected}")
    message(FATAL_ERROR "Dependency SDK ${_key} mismatch: '${LEGACY_SDK_${_key}}', expected '${_expected}'")
  endif()
endforeach()
if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  message(FATAL_ERROR "Dependency SDK mode currently supports GCC/MinGW only")
endif()
if(NOT CMAKE_BUILD_TYPE STREQUAL "Release" OR is_multi_config)
  message(FATAL_ERROR "Dependency SDK mode currently requires a single-config Release build")
endif()
find_package(Threads REQUIRED)
include("${_sdk_root}/LegacyDependenciesConfig.cmake")
# Required targets must be genuinely imported binary/interface targets. No silent
# source fallback: missing dependencies stop configuration immediately.
foreach(_target IN ITEMS meshoptimizer Recast Detour SDL3::SDL3 Jolt
    zlibstatic libzstd_static legacy_imgui_core imguizmo)
  if(NOT TARGET ${_target})
    message(FATAL_ERROR "Precompiled dependency SDK is missing target ${_target}")
  endif()
  get_target_property(_imported ${_target} IMPORTED)
  if(NOT _imported)
    message(FATAL_ERROR "SDK target ${_target} is not imported; source dependency builds are forbidden in PRECOMPILED_LIBS mode")
  endif()
  get_target_property(_type ${_target} TYPE)
  if(NOT _type STREQUAL "INTERFACE_LIBRARY")
    get_target_property(_location ${_target} IMPORTED_LOCATION_RELEASE)
    if(NOT _location)
      get_target_property(_location ${_target} IMPORTED_LOCATION)
    endif()
    if(NOT _location OR NOT EXISTS "${_location}")
      message(FATAL_ERROR "SDK target ${_target} has no existing Release library: ${_location}")
    endif()
  endif()
endforeach()
# Prefer the SDK's own public/generated zlib headers. Published packages can
# have standalone, formerly bundled, or source-local configuration layouts.
# Do not infer a build path with string replacement: an SDK may omit that tree.
set(_sdk_zlib_candidates "${_sdk_root}/_deps/zlib-src/zlib.h")
file(GLOB _sdk_legacy_zlib "${_sdk_root}/_deps/*-src/contrib/zlib/zlib.h")
list(APPEND _sdk_zlib_candidates ${_sdk_legacy_zlib})
set(_sdk_zlib_includes "")
foreach(_sdk_zlib_header IN LISTS _sdk_zlib_candidates)
  if(NOT EXISTS "${_sdk_zlib_header}")
    continue()
  endif()
  get_filename_component(_sdk_zlib_source "${_sdk_zlib_header}" DIRECTORY)
  string(REPLACE "-src/" "-build/" _sdk_zlib_generated "${_sdk_zlib_source}")
  # The standalone root ends in -src, so it needs a separate suffix replacement.
  string(REGEX REPLACE "-src$" "-build" _sdk_zlib_generated "${_sdk_zlib_generated}")
  if(EXISTS "${_sdk_zlib_generated}/zconf.h")
    set(_sdk_zlib_includes "${_sdk_zlib_generated}" "${_sdk_zlib_source}")
  elseif(EXISTS "${_sdk_zlib_source}/zconf.h")
    set(_sdk_zlib_includes "${_sdk_zlib_source}")
  endif()
  if(_sdk_zlib_includes)
    break()
  endif()
endforeach()
if(NOT _sdk_zlib_includes)
  # Public headers only: retain the prebuilt zlibstatic archive. The engine uses
  # the stable, unprefixed zlib 1.x API (not private structures or custom builds).
  # Never silently select unrelated host headers or compile a fallback library.
  get_filename_component(_sdk_zlib_public_headers
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/zlib-headers" ABSOLUTE)
  if(NOT EXISTS "${_sdk_zlib_public_headers}/zlib.h" OR
     NOT EXISTS "${_sdk_zlib_public_headers}/zconf.h")
    message(FATAL_ERROR "Missing vendored public zlib headers; update the complete source checkout")
  endif()
  set(_sdk_zlib_includes "${_sdk_zlib_public_headers}")
  message(STATUS "Dependency SDK omits usable zlib headers; using vendored zlib 1.3.1 public headers with its prebuilt archive")
endif()
set_property(TARGET zlibstatic APPEND PROPERTY INTERFACE_INCLUDE_DIRECTORIES
  ${_sdk_zlib_includes})
message(STATUS "LegacyEngine: precompiled dependency SDK ${_sdk_root} (no fetched dependency compilation)")
