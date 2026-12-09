#!/usr/bin/env bash
# Build the LegacyEngine ImGui editor and player on Linux.
#
# Source mode (default) downloads and builds SDL3, Jolt, Dear ImGui and the
# other dependencies. --prebuilt uses the published binary dependency SDK.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

jobs="$(nproc 2>/dev/null || echo 2)"
build_dir="build"
prebuilt="OFF"
clean=0
run=0

usage() {
    cat <<'USAGE'
Usage: scripts/build-engine.sh [options]

  --source        Build dependencies from source (default).
  --prebuilt      Use the prebuilt binary dependency SDK (needs GCC 13+).
  --jobs N        Parallel build jobs (default: all cores).
  --build-dir DIR Build directory (default: build).
  --clean         Delete the build directory first.
  --run           Launch ./<build-dir>/LegacyEngine after building.
  -h, --help      Show this help.

Requires: CMake 3.20+, a C++17 compiler (GCC 13+ for the Luau SDK),
Git, Python 3 and the Linux window/audio/OpenGL development packages.
See docs/building.md for the full dependency list.
USAGE
}

while [ $# -gt 0 ]; do
    case "$1" in
        --source) prebuilt="OFF"; shift ;;
        --prebuilt) prebuilt="ON"; shift ;;
        --jobs|-j) jobs="${2:?--jobs needs a value}"; shift 2 ;;
        --build-dir) build_dir="${2:?--build-dir needs a value}"; shift 2 ;;
        --clean) clean=1; shift ;;
        --run) run=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

for tool in cmake git python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Missing required tool: $tool" >&2
        exit 1
    fi
done
if ! command -v g++ >/dev/null 2>&1 && ! command -v clang++ >/dev/null 2>&1; then
    echo "Missing a C++17 compiler (install g++ or clang++)." >&2
    exit 1
fi

if command -v ninja >/dev/null 2>&1; then
    generator="Ninja"
else
    generator="Unix Makefiles"
fi

if [ "$clean" -eq 1 ]; then
    echo "Removing $build_dir"
    rm -rf "$build_dir"
fi

echo "Configuring LegacyEngine (dependencies: $([ "$prebuilt" = ON ] && echo prebuilt || echo source), generator: $generator)"
cmake -S . -B "$build_dir" -G "$generator" \
    -DCMAKE_BUILD_TYPE=Release \
    -DPRECOMPILED_LIBS="$prebuilt"

echo "Building LegacyEngine and LegacyPlayer with $jobs job(s)"
cmake --build "$build_dir" --target LegacyEngine LegacyPlayer --parallel "$jobs"

echo
echo "Built: $build_dir/LegacyEngine"
echo "Built: $build_dir/LegacyPlayer"

if [ "$run" -eq 1 ]; then
    exec "$build_dir/LegacyEngine"
fi
