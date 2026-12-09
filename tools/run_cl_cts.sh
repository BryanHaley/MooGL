#!/bin/bash
# Runs the OpenCL-CTS tests in tests/cl/cts_curated.txt against MooCL, on the
# Metal GPU device and then on the CPU device.
# Fails when a test fails or the whole run takes longer than BUDGET seconds.
# Usage: tools/run_cl_cts.sh [binary-name-filter]
#   DEVICES="gpu" runs one device only.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cts=$root/build/cl-cts
budget=${BUDGET:-900}
logs=$root/build/cl-cts-logs
mkdir -p "$logs"
# an empty kernel cache, so the time doesn't depend on earlier runs
cache=$(mktemp -d "$logs/kernel-cache.XXXXXX") || exit 1
export POCL_CACHE_DIR=$cache
trap 'rm -rf "$cache"' EXIT
start=$SECONDS
failed=0

for dev in ${DEVICES:-gpu cpu}; do
    echo "$dev:"
    n=0
    while read -r first rest; do
        [ -z "$first" ] || [[ "$first" == \#* ]] && continue
        # "gpu: test ..." or "cpu: test ..." runs on that device only
        if [[ "$first" == *: ]]; then
            [ "${first%:}" != "$dev" ] && continue
            read -r bin subtests <<< "$rest"
        else
            bin=$first
            subtests=$rest
        fi
        [ -n "${1:-}" ] && [[ "$bin" != *"$1"* ]] && continue
        exe=$(find "$cts" -name "$bin" -type f -perm +111 | head -1)
        if [ -z "$exe" ]; then
            echo "  MISSING $bin (run tools/build_cl_cts.sh)"
            failed=1
            continue
        fi
        t0=$SECONDS
        n=$((n + 1))
        log=$logs/$dev-$n-$bin.log
        # shellcheck disable=SC2086
        (cd "$(dirname "$exe")" && CL_DEVICE_TYPE=$dev timeout 600 "$exe" -w $subtests) > "$log" 2>&1
        rc=$?
        summary=$(grep -E "^(PASSED|FAILED) [0-9]+ of [0-9]+|^PASSED test\.|^FAILED test\." "$log" | tail -1)
        printf '  %-5s %-40s %4ds  %s\n' "$([ $rc -eq 0 ] && echo ok || echo FAIL)" "$bin ${subtests:0:12}" $((SECONDS - t0)) "$summary"
        [ $rc -ne 0 ] && failed=1
    done < "$root/tests/cl/cts_curated.txt"
done

total=$((SECONDS - start))
echo "curated CTS: $total s of a $budget s budget; logs in $logs"
if [ $total -gt "$budget" ]; then
    echo "over budget"
    failed=1
fi
exit $failed
