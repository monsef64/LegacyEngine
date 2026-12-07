#!/usr/bin/env bash
set -euo pipefail
: "${PLATFORM:?Set PLATFORM}"
# LuaJIT's producer uses GNU Make even though the engine uses Ninja. Resolve
# the actual executable in the build shell; native Windows CMake can otherwise
# miss MSYS2's /usr/bin tools. Consumers import the archive and need no Make.
luajit_make="$(command -v gmake || command -v make || true)"
if [[ -z "$luajit_make" ]]; then
  echo "GNU Make is required to produce the LuaJIT dependency SDK (install MSYS2 make or build-essential)." >&2
  exit 1
fi
if [[ "$PLATFORM" == windows-* ]]; then
  luajit_make="$(cygpath -m "$luajit_make")"
fi
extra=("-DLEGACY_LUAJIT_MAKE:FILEPATH=$luajit_make")
if [[ "$PLATFORM" == windows-x86_64-msvcrt ]]; then
  extra+=(-DLEGACY_WINDOWS7=ON)
fi
cmake -S . -B dependency-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=OFF -DLEGACY_BUILD_DEPENDENCY_SDK=ON \
  -DLEGACY_VENDORED_SDL=ON -DLEGACY_PHYSICS_LTO=OFF "${extra[@]}"
cmake --build dependency-build --target legacy_dependency_binaries --parallel 2
python3 tools/package_dependencies.py --build dependency-build --platform "$PLATFORM" --output dependency-packages
# Force relocation and remove producer sources/binaries to catch leaked paths.
mv dependency-build dependency-build-hidden
extra=()
if [[ "$PLATFORM" == windows-x86_64-msvcrt ]]; then extra+=(-DLEGACY_WINDOWS7=ON); fi
sdk="$PWD/dependency-packages/dependencies-$PLATFORM"
cmake -S . -B binary-consumer -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=True -DPRECOMPILED_LIBS_ROOT="$sdk" "${extra[@]}"
cmake --build binary-consumer --target LegacyEngine LegacyPlayer --parallel 2
