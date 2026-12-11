#!/usr/bin/env python3
"""Apply the small, reproducible CEGUI 0.8.7 compatibility patch set."""
from __future__ import annotations

import pathlib
import sys


def replace_once(path: pathlib.Path, old: str, new: str) -> None:
    text = path.read_text(encoding="utf-8")
    count = text.count(old)
    if count == 1:
        path.write_text(text.replace(old, new), encoding="utf-8")
    elif count == 0 and new in text:
        return  # The source tree may have been configured more than once.
    else:
        raise SystemExit(f"Unexpected CEGUI source layout in {path}: found {count} copies of {old!r}")


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: patch_cegui.py <cegui-source-root>")
    root = pathlib.Path(sys.argv[1]).resolve()
    cmake = root / "CMakeLists.txt"
    if not cmake.is_file() or "set( CEGUI_VERSION_PATCH 7)" not in cmake.read_text(encoding="utf-8"):
        raise SystemExit(f"Expected the pinned CEGUI 0.8.7 source at {root}")

    replace_once(cmake, "cmake_policy(SET CMP0017 OLD)", "cmake_policy(SET CMP0017 NEW)")
    replace_once(cmake, "cmake_policy(SET CMP0045 OLD)", "cmake_policy(SET CMP0045 NEW)")
    replace_once(
        root / "cegui/src/XMLParserModules/RapidXML/XMLParser.cpp",
        "if (childNode->value() != '\\0')",
        "if (childNode->value()[0] != '\\0')",
    )

    # This legacy build predates CMake subprojects and uses the consumer's global
    # source/build roots in helper macros. Scope those paths to CEGUI's own project
    # so FetchContent can add it below LegacyEngine without corrupting include paths.
    for relative in (
        "cmake/CEGUIMacros.cmake",
        "cegui/src/RendererModules/OpenGL/CMakeLists.txt",
    ):
        path = root / relative
        text = path.read_text(encoding="utf-8")
        text = text.replace("${CMAKE_SOURCE_DIR}", "${PROJECT_SOURCE_DIR}")
        text = text.replace("${CMAKE_BINARY_DIR}", "${PROJECT_BINARY_DIR}")
        path.write_text(text, encoding="utf-8")

    # CEGUI's OpenGL 3 renderer only needs loader declarations and dispatch. The
    # engine already loads GL through GLAD, so do not pull in a second loader or
    # require an Epoxy binary just to compile this renderer.
    epoxy = root / "cmake/FindEpoxy.cmake"
    epoxy.write_text(
        """################################################################################
# LegacyEngine supplies a GLAD-backed, header-only Epoxy compatibility surface.
################################################################################
find_path(EPOXY_H_PATH NAMES epoxy/gl.h)
mark_as_advanced(EPOXY_H_PATH)
if (EPOXY_H_PATH)
    set(EPOXY_FOUND TRUE)
    set(Epoxy_FOUND TRUE)
    set(EPOXY_INCLUDE_DIR ${EPOXY_H_PATH})
    set(EPOXY_LIBRARIES \"\")
else()
    set(EPOXY_FOUND FALSE)
    set(Epoxy_FOUND FALSE)
    set(EPOXY_INCLUDE_DIR)
    set(EPOXY_LIBRARIES)
endif()
""",
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
