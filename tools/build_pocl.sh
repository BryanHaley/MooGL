#!/bin/bash
# Builds MooCL: PoCL with its CPU drivers and the Metal driver, installed into
# build/pocl/install (lib/libmoocl.dylib, lib/pocl/ drivers, share/pocl/).
# Needs build/clspv (tools/build_clspv.sh) and SPIRV-Cross (tools/build_deps.sh).
# LLVM_CONFIG picks the LLVM (18-23) PoCL compiles CPU kernels with; Homebrew's
# llvm and lld do for development.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/pocl
llvm_config=${LLVM_CONFIG:-/opt/homebrew/opt/llvm/bin/llvm-config}
lld_include=${LLD_INCLUDE:-/opt/homebrew/opt/lld/include}
sc=$root/submodules/SPIRV-Cross/build
sc_libs=""
for l in c msl glsl hlsl cpp reflect util core; do
    sc_libs="$sc_libs;$sc/libspirv-cross-$l.a"
done

# configure only the first time and when this script changes
if [ ! -f "$out/build.ninja" ] || [ "$0" -nt "$out/build.ninja" ]; then
cmake -S "$root/submodules/pocl" -B "$out" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$out/install" \
    -DWITH_LLVM_CONFIG="$llvm_config" \
    -DSTATIC_LLVM=ON \
    -DENABLE_ICD=OFF \
    -DPOCL_LIBRARY_NAME=moocl \
    -DENABLE_HOST_CPU_DEVICES=ON \
    -DENABLE_OPENCL_3_1=ON \
    -DENABLE_TESTS=OFF \
    -DENABLE_EXAMPLES=OFF \
    -DHOST_CPU_CACHELINE_SIZE=128 \
    -DCMAKE_CXX_FLAGS="-I$lld_include" \
    -DCMAKE_SHARED_LINKER_FLAGS="-L/opt/homebrew/lib -lxcselect" \
    -DCMAKE_EXE_LINKER_FLAGS="-L/opt/homebrew/lib -lxcselect" \
    -DENABLE_METAL=ON \
    -DCLSPV_INCLUDE_DIR="$root/submodules/clspv/include" \
    -DCLSPV_CORE_LIBRARY="$root/build/clspv/lib/libclspv_core.dylib" \
    -DSPIRV_HEADERS_INCLUDE_DIR="$root/submodules/SPIRV-Headers/include" \
    -DSPIRV_CROSS_INCLUDE_DIR="$root/submodules/SPIRV-Cross" \
    -DSPIRV_CROSS_LIBRARIES="${sc_libs#;}" > "$out.cmake.log" 2>&1 || { tail -30 "$out.cmake.log"; exit 1; }
fi
cmake --build "$out" -j "${JOBS:-8}"
# reinstalling makes install_name_tool complain about rpaths it already removed
cmake --install "$out" > "$out.install.log" 2>&1 || { tail -20 "$out.install.log"; exit 1; }
