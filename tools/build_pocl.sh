#!/bin/bash
# Builds MooCL: PoCL with its CPU drivers and the Metal driver, installed into
# build/pocl/install (lib/libmoocl.dylib, lib/pocl/ drivers, share/pocl/).
# Needs build/clspv and the SPIR-V translator (tools/build_clspv.sh) and SPIRV-Cross (tools/build_deps.sh).
# PoCL's CPU compiler links statically to the LLVM, clang and lld that
# tools/build_clspv.sh builds, so nothing points into Homebrew.
# The platform is named Apple, as Apple's OpenCL is: apps such as darktable
# only turn on platforms they know by name. ICD support needs no loader to
# build, only to run PoCL's own tests, so the loader check is skipped.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$root/build/pocl
llvm_build=$root/build/clspv/third_party/llvm
llvm_src=$root/submodules/clspv/third_party/llvm
# clang finds the macOS SDK through this; this LLVM has no default sysroot
export SDKROOT=${SDKROOT:-$(xcrun --show-sdk-path)}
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
    -DWITH_LLVM_CONFIG="$llvm_build/bin/llvm-config" \
    -DSTATIC_LLVM=ON \
    -DENABLE_ICD=ON \
    -DDEFAULT_ENABLE_ICD=ON \
    -DENABLE_POCLCC=OFF \
    -DPOCL_LIBRARY_NAME=moocl \
    -DPOCL_PLATFORM_NAME=Apple \
    -DPOCL_PLATFORM_VENDOR="The MooGL Project" \
    -DENABLE_HOST_CPU_DEVICES=ON \
    -DENABLE_TESTS=OFF \
    -DENABLE_EXAMPLES=OFF \
    -DHOST_CPU_CACHELINE_SIZE=128 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-13.0}" \
    -DCMAKE_CXX_FLAGS="-I$llvm_src/lld/include -I$llvm_src/clang/include -I$llvm_build/tools/clang/include" \
    -DENABLE_HWLOC=OFF \
    -DENABLE_OPENCL_3_1=ON \
    -DENABLE_SPIRV=ON \
    -DENABLE_CONFORMANCE=ON \
    -DLLVM_SPIRV_ROOT="$root/build/spirv-llvm-translator/install" \
    -DHOST_LLVM_SPIRV="$root/build/spirv-llvm-translator/install/bin/llvm-spirv" \
    -DCMAKE_DISABLE_FIND_PACKAGE_LIBJPEG_TURBO=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_onnxruntime=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_OpenCV=ON \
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
