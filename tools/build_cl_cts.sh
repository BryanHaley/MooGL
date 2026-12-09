#!/bin/bash
# Builds OpenCL-CTS against MooCL (PoCL in build/pocl/install) into build/cl-cts.
# Usage: tools/build_cl_cts.sh [test_target ...]   (default: the ones tests/cl/cts_curated.txt uses)
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/cl-cts
targets=("$@")
if [ ${#targets[@]} -eq 0 ]; then
    targets=($(grep -v '^#' "$root/tests/cl/cts_curated.txt" | awk 'NF {print ($1 ~ /:$/) ? $2 : $1}' | sort -u))
fi
# test_compiler and test_spirv_new assemble and check SPIR-V while building,
# with clspv's SPIRV-Tools
spv_tools=$root/build/clspv/third_party/SPIRV-Tools/tools
cmake --build "$root/build/clspv" --target spirv-as spirv-val > /dev/null
cmake -S "$root/submodules/OpenCL-CTS" -B "$out" -G Ninja \
    -DSPIRV_TOOLS_DIR="$spv_tools" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCL_INCLUDE_DIR="$root/submodules/OpenCL-Headers" \
    -DCMAKE_CXX_FLAGS="-I$root/tests/cl/apple-headers" \
    -DCMAKE_C_FLAGS="-I$root/tests/cl/apple-headers" \
    -DSPIRV_INCLUDE_DIR="$root/submodules/SPIRV-Headers" \
    -DCL_LIB_DIR="$root/build/pocl/install/lib" \
    -DOPENCL_LIBRARIES=moocl \
    -DCMAKE_BUILD_RPATH="$root/build/pocl/install/lib" > "$out.cmake.log" 2>&1 || { tail -20 "$out.cmake.log"; exit 1; }
PATH="$spv_tools:$PATH" \
    cmake --build "$out" -j "${JOBS:-8}" --target "${targets[@]}"
