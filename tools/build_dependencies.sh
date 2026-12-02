#!/usr/bin/env bash
set -euo pipefail
: "${PLATFORM:?Set PLATFORM}"
export LUAU_REVISION=97b2f4bf9cd935bed666f3e643a3b749b4d22f38
bash tools/build_luau.sh
extra=(-DLEGACY_LUAU_ROOT="$PWD/luau-packages/$PLATFORM")
if [[ "$PLATFORM" == windows-x86_64-msvcrt ]]; then
  extra+=(-DLEGACY_WINDOWS7=ON)
fi
cmake -S . -B dependency-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=OFF -DLEGACY_BUILD_DEPENDENCY_SDK=ON \
  -DLEGACY_VENDORED_SDL=ON -DLEGACY_PHYSICS_LTO=OFF "${extra[@]}"
cmake --build dependency-build --target legacy_dependency_binaries --parallel 2
python3 tools/package_dependencies.py --build dependency-build --platform "$PLATFORM" --output dependency-packages --luau "luau-packages/$PLATFORM"
# Force relocation and remove producer sources/binaries to catch leaked paths.
mv dependency-build dependency-build-hidden
mv luau-packages luau-packages-hidden
extra=()
if [[ "$PLATFORM" == windows-x86_64-msvcrt ]]; then extra+=(-DLEGACY_WINDOWS7=ON); fi
sdk="$PWD/dependency-packages/dependencies-$PLATFORM"
cmake -S . -B binary-consumer -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DPRECOMPILED_LIBS=True -DPRECOMPILED_LIBS_ROOT="$sdk" "${extra[@]}"
cmake --build binary-consumer --target LegacyEngine LegacyPlayer --parallel 2
