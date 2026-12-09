#!/bin/bash
# Builds clspv (and the LLVM it pins) into build/clspv as libclspv_core.dylib,
# which MooCL's Metal driver in PoCL uses to turn OpenCL C into SPIR-V.
# Run tools/fetch_clspv_deps.sh first.
# Only clspv's C API is exported, so its LLVM can't mix with another LLVM in
# the same process (macOS merges C++ weak symbols across libraries).
# The same LLVM build, with lld, is what PoCL's CPU compiler links statically.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/clspv
mkdir -p "$out"
cmake -S "$root/submodules/clspv" -B "$out" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}" \
    -DCLSPV_SHARED_LIB=ON \
    -DLLVM_ENABLE_ZSTD=OFF \
    -DLLVM_ENABLE_LIBXML2=OFF \
    -DLLVM_ENABLE_PROJECTS="clang;lld" \
    -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-exported_symbol,_clspv* -Wl,-exported_symbol,__ZN5clspv*" \
    -DCLSPV_BUILD_TESTS=OFF \
    -DENABLE_CLSPV_OPT=OFF \
    -DSKIP_CLSPV_INSTALL=ON
cmake --build "$out" -j "${JOBS:-8}" --target clspv_core clspv
# PoCL's CPU compiler uses the same LLVM, with lld to link kernels
cmake --build "$out" -j "${JOBS:-8}" --target llvm-libraries lldMachO lldCommon \
    llvm-config llc opt llvm-as llvm-dis llvm-link clang
# The SPIR-V reader for clCreateProgramWithIL, on the same LLVM. It wants
# newer SPIR-V headers than clspv's, at the commit it names.
tr_headers=$root/build/spirv-headers-translator
tag=$(cat "$root/submodules/SPIRV-LLVM-Translator/spirv-headers-tag.conf")
if [ "$(cat "$tr_headers.tag" 2>/dev/null)" != "$tag" ]; then
    git -C "$root/submodules/SPIRV-Headers" cat-file -e "$tag" 2>/dev/null ||
        git -C "$root/submodules/SPIRV-Headers" fetch -q origin "$tag"
    rm -rf "$tr_headers" && mkdir -p "$tr_headers"
    git -C "$root/submodules/SPIRV-Headers" archive "$tag" | tar -x -C "$tr_headers"
    echo "$tag" > "$tr_headers.tag"
fi
cmake -S "$root/submodules/SPIRV-LLVM-Translator" -B "$root/build/spirv-llvm-translator" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}" \
    -DLLVM_DIR="$out/third_party/llvm/lib/cmake/llvm" \
    -DLLVM_SPIRV_INCLUDE_TESTS=OFF \
    -DLLVM_EXTERNAL_SPIRV_HEADERS_SOURCE_DIR="$tr_headers"
cmake --build "$root/build/spirv-llvm-translator" -j "${JOBS:-8}"
cmake --install "$root/build/spirv-llvm-translator" \
    --prefix "$root/build/spirv-llvm-translator/install" > /dev/null
