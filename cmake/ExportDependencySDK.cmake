file(WRITE "${CMAKE_BINARY_DIR}/sdk-build-root.txt" "${CMAKE_BINARY_DIR}")
# Producer-only: export the fetched binary target graph, never engine targets.
function(legacy_collect_sdk_targets directory)
  get_property(_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_target IN LISTS _targets)
    # Only the static zlib ABI is consumed; do not package its optional shared twin.
    if(_target STREQUAL "zlib")
      continue()
    endif()
    get_target_property(_type ${_target} TYPE)
    if(_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|INTERFACE_LIBRARY)$")
      set_property(GLOBAL APPEND PROPERTY LEGACY_SDK_TARGETS ${_target})
    endif()
  endforeach()
  get_property(_children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(_child IN LISTS _children)
    legacy_collect_sdk_targets("${_child}")
  endforeach()
endfunction()
get_property(_children DIRECTORY PROPERTY SUBDIRECTORIES)
foreach(_child IN LISTS _children)
  # SDL already exports separate headers/static packages. Re-exporting its
  # headers makes its own static export ambiguous in CMake.
  if(NOT _child STREQUAL "${sdl3_SOURCE_DIR}" AND NOT _child STREQUAL "${SDL3_SOURCE_DIR}")
    legacy_collect_sdk_targets("${_child}")
  endif()
endforeach()
get_property(_sdk_targets GLOBAL PROPERTY LEGACY_SDK_TARGETS)
list(APPEND _sdk_targets legacy_imgui_core legacy_rmlui_platform)
list(REMOVE_DUPLICATES _sdk_targets)
export(TARGETS ${_sdk_targets} FILE "${CMAKE_BINARY_DIR}/sdk-targets.cmake")
add_custom_target(legacy_dependency_binaries DEPENDS ${_sdk_targets} SDL3-static)
set(_sdk_aliases "")
foreach(_name meshoptimizer Recast Detour Jolt zlibstatic libzstd_static legacy_imgui_core imguizmo
    Freetype::Freetype)
  get_target_property(_alias ${_name} ALIASED_TARGET)
  if(_alias)
    string(APPEND _sdk_aliases "if(NOT TARGET ${_name})\n  add_library(${_name} ALIAS ${_alias})\nendif()\n")
  endif()
endforeach()
# RmlUi's core export uses the upstream EXPORT_NAME "Core". Add its public
# namespace alias only after importing the dependency target set.
string(APPEND _sdk_aliases
  "if(NOT TARGET RmlUi::Core)\n  add_library(RmlUi::Core ALIAS Core)\nendif()\n")
file(WRITE "${CMAKE_BINARY_DIR}/sdk-aliases.cmake" "${_sdk_aliases}")
string(REGEX MATCH "^[0-9]+" _major "${CMAKE_CXX_COMPILER_VERSION}")
file(WRITE "${CMAKE_BINARY_DIR}/LegacyDependenciesVersion.cmake"
  "set(LEGACY_SDK_FORMAT 1)\nset(LEGACY_SDK_JOLT_MEMORY_REVISION 2)\nset(LEGACY_SDK_SYSTEM ${CMAKE_SYSTEM_NAME})\nset(LEGACY_SDK_PROCESSOR ${CMAKE_SYSTEM_PROCESSOR})\nset(LEGACY_SDK_POINTER_SIZE ${CMAKE_SIZEOF_VOID_P})\nset(LEGACY_SDK_COMPILER ${CMAKE_CXX_COMPILER_ID})\nset(LEGACY_SDK_COMPILER_MAJOR ${_major})\nset(LEGACY_SDK_WINDOWS7 ${LEGACY_WINDOWS7})\n")
