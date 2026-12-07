#!/usr/bin/env bash
set -euo pipefail
git clone --filter=blob:none https://github.com/luau-lang/luau.git luau-source
git -C luau-source checkout --detach "$LUAU_REVISION"
extra=()
if [[ "$PLATFORM" == windows-x86_64-msvcrt ]]; then
  extra+=('-DCMAKE_C_FLAGS=-DWINVER=0x0601 -D_WIN32_WINNT=0x0601' '-DCMAKE_CXX_FLAGS=-DWINVER=0x0601 -D_WIN32_WINNT=0x0601')
fi
cmake -S luau-source -B luau-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_C_COMPILER=gcc \
  -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DLUAU_BUILD_CLI=OFF -DLUAU_BUILD_TESTS=OFF -DLUAU_BUILD_WEB=OFF \
  -DLUAU_BUILD_SHARED=OFF -DLUAU_EXTERN_C=OFF "${extra[@]}"
cmake --build luau-build --target Luau.VM Luau.Compiler --parallel 4
python3 tools/package_luau.py --source luau-source --build luau-build \
  --output luau-packages --platform "$PLATFORM"
