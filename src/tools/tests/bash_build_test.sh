#!/usr/bin/env bash
set -euo pipefail
root="$1"
bash -n "$root/build.sh" "$root/src/build.sh"
bash "$root/build.sh" --check
bash "$root/build.sh" --config Debug --check
bash "$root/build.sh" --config Release --check
bash "$root/build.sh" --debug --check
bash "$root/build.sh" --release --check
if bash "$root/build.sh" --debug --release --check >/dev/null 2>&1; then
    printf 'Build script accepted conflicting modes\n' >&2
    exit 1
fi
if bash "$root/build.sh" --config invalid --check >/dev/null 2>&1; then
    printf 'Build script accepted invalid configuration\n' >&2
    exit 1
fi
if bash "$root/src/build.sh" 0 >/dev/null 2>&1; then
    printf 'Build script accepted zero jobs\n' >&2
    exit 1
fi
printf 'Bash build scripts passed\n'
