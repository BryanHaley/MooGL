#!/bin/bash
# Runs the OpenCL-CTS tests in tests/cl/cts_curated.txt against MooCL.
# Fails when a test fails or the whole run takes longer than BUDGET seconds.
# Usage: tools/run_cl_cts.sh [binary-name-filter]
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cts=$root/build/cl-cts
budget=${BUDGET:-300}
logs=$root/build/cl-cts-logs
mkdir -p "$logs"
start=$SECONDS
failed=0

while read -r bin subtests; do
    [ -z "$bin" ] || [[ "$bin" == \#* ]] && continue
    [ -n "${1:-}" ] && [[ "$bin" != *"$1"* ]] && continue
    exe=$(find "$cts" -name "$bin" -type f -perm +111 | head -1)
    if [ -z "$exe" ]; then
        echo "  MISSING $bin (run tools/build_cl_cts.sh)"
        failed=1
        continue
    fi
    t0=$SECONDS
    # shellcheck disable=SC2086
    (cd "$(dirname "$exe")" && CL_DEVICE_TYPE=${CL_DEVICE_TYPE:-gpu} timeout 600 "$exe" $subtests) > "$logs/$bin.log" 2>&1
    rc=$?
    summary=$(grep -E "^(PASSED|FAILED) [0-9]+ of [0-9]+|^PASSED test\.|^FAILED test\." "$logs/$bin.log" | tail -1)
    printf '  %-5s %-22s %4ds  %s\n' "$([ $rc -eq 0 ] && echo ok || echo FAIL)" "$bin" $((SECONDS - t0)) "$summary"
    [ $rc -ne 0 ] && failed=1
done < "$root/tests/cl/cts_curated.txt"

total=$((SECONDS - start))
echo "curated CTS: $total s of a $budget s budget; logs in $logs"
if [ $total -gt "$budget" ]; then
    echo "over budget"
    failed=1
fi
exit $failed
