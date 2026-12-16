#!/bin/bash
# Copyright (C) The MooGL Project
#
# Builds glcts, the Khronos conformance runner, from submodules/VK-GL-CTS
# (MooGL's fork, built for its "mgl" target). Run it again after the submodule
# moves; it only rebuilds what changed.
#
#   tools/build_cts.sh
#
# Needs cmake, ninja and python3. The first run also fetches the CTS's own
# dependencies, which takes a while.

set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
cts=submodules/VK-GL-CTS

git submodule sync --quiet "$cts"
git submodule update --init "$cts"

(cd "$cts" && python3 external/fetch_sources.py)

if [ ! -f "$cts/build/CMakeCache.txt" ]; then
    cmake -S "$cts" -B "$cts/build" -G Ninja -Wno-dev -DCMAKE_BUILD_TYPE=Release -DDEQP_TARGET=mgl \
        -DMGL_LIBRARY_PATH="$root/build/libmoogl.dylib"
fi

cmake --build "$cts/build" --target glcts
echo "built $cts/build/external/openglcts/modules/glcts"
