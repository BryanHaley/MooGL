#!/bin/bash
# Copyright (C) The MooGL Project
#
# The full test tier: the fast tier, the extended tests, the window tests and
# every CTS list. A step fails if any case in it doesn't pass. Every step
# runs even after one fails; the script exits 1 if any did.
#
#   tools/test_full.sh [step ...]     steps: fast spec window <CTS suite name>
#
# Needs glcts (tools/build_cts.sh) and a logged-in desktop for the window tests.

set -uo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
jobs="$(sysctl -n hw.ncpu)"

steps=("$@")
[ ${#steps[@]} -eq 0 ] && steps=(fast spec window $(make -s cts-suites))

failed=()
for step in "${steps[@]}"; do
    echo "== $step"
    case "$step" in
        fast)   make -j"$jobs" test-fast REAL_GPU=1 ;;
        spec)   make -j"$jobs" spec-check ;;
        window) make -j"$jobs" window-test ;;
        *)      make -j"$jobs" cts-check SUITE="$step" ;;
    esac || failed+=("$step")
done

if [ ${#failed[@]} -ne 0 ]; then
    echo "failed: ${failed[*]}"
    exit 1
fi
echo "all steps passed"
