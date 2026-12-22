#!/bin/bash
# Copyright (C) The MooGL Project
#
# Runs a command from the repo's root inside the macOS container named by $IMAGE.
#   IMAGE=ctrhub.bhaley.net/macos-container:latest tools/ci_container.sh make test-fast

set -euo pipefail

cd "$(dirname "$0")/.."

summary=()
[ -n "${GITHUB_STEP_SUMMARY:-}" ] && summary=(-v "$GITHUB_STEP_SUMMARY:/summary" -e GITHUB_STEP_SUMMARY=/summary)

# The checkout belongs to another user, which git refuses unless told otherwise.
exec docker run --rm -v "$PWD:/w" -w /w ${summary[@]+"${summary[@]}"} \
    -e GIT_CONFIG_COUNT=1 -e GIT_CONFIG_KEY_0=safe.directory -e GIT_CONFIG_VALUE_0='*' \
    "$IMAGE" "$@"
