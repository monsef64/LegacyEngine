#!/usr/bin/env bash
# CPU/stub-GL regression checks, not a driver/GPU acceptance test.
set -euo pipefail
cd "$(dirname "$0")/.."
compiler="${CXX:-c++}"
output="${STREAMING_TEST_BUILD_DIR:-.cache/streaming-upload-tests}"
mkdir -p "$output"
flags=(-std=c++17 -O1 -g -UNDEBUG -Isrc -Ithird_party/glad/include)
if [[ "${SANITIZE:-1}" == 1 ]]; then
    flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
fi
"$compiler" "${flags[@]}" docs/manual/chunked-upload.cpp -o "$output/chunked-upload"
"$output/chunked-upload"
for test in buffer-upload texture-upload; do
    "$compiler" "${flags[@]}" "docs/manual/$test.cpp" \
        third_party/glad/src/gl.c -ldl -o "$output/$test"
    "$output/$test"
done
