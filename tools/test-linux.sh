#!/usr/bin/env bash
# Run in an isolated checkout with CMake, Ninja and both compilers on PATH.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
options=()
if [[ -n ${LU_ASSETS_SOURCE:-} ]]; then
    options+=("-DFETCHCONTENT_SOURCE_DIR_LU_ASSETS=$(realpath "$LU_ASSETS_SOURCE")")
fi
for compiler in g++ clang++; do
    build="build-$compiler"
    "$compiler" --version | head -n 1
    cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        "-DCMAKE_CXX_COMPILER=$compiler" "${options[@]}"
    nice -n 10 cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
    ctest --test-dir "$build" --output-on-failure
done
