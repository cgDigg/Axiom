#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
for entry in build.sh src/build.sh; do
    for style in split joined; do
        args=(-j 3)
        [[ "$style" != joined ]] || args=(-j3)
        output="$(bash "$root/$entry" --check "${args[@]}")"
        [[ "$output" == *'jobs=3'* ]] || exit 1
    done
    for invalid in 0 -1 bad; do
        if bash "$root/$entry" --check -j "$invalid" >/dev/null 2>&1; then exit 1; fi
    done
    if bash "$root/$entry" --check -j >/dev/null 2>&1; then exit 1; fi
done
printf '%s\n' 'Bash -j forwarding and invalid count checks passed'
