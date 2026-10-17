#!/usr/bin/env bash
set -euo pipefail
root="$1"
bash -n "$root/build.sh" "$root/src/build.sh"
bash "$root/build.sh" --check
if bash "$root/src/build.sh" 0 >/dev/null 2>&1; then
    printf 'Build script accepted zero jobs\n' >&2
    exit 1
fi
printf 'Bash build scripts passed\n'
