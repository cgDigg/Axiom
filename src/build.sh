#!/usr/bin/env bash
set -euo pipefail
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$source_dir/build-bash"
install_dir="${AXIOM_INSTALL_PREFIX:-$source_dir/dist}"
jobs="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
if [[ "${1:-}" == "--check" ]]; then
    [[ $# -eq 1 ]] || exit 2
    command -v cmake >/dev/null
    command -v ctest >/dev/null
    printf 'Bash build environment ready\n'
    exit 0
fi
if [[ $# -gt 0 ]]; then jobs="$1"; fi
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { printf 'Jobs must be positive\n' >&2; exit 2; }
[[ $# -le 1 ]] || { printf 'usage: bash src/build.sh [jobs|--check]\n' >&2; exit 2; }
# Atomic directory lock avoids two instances sharing a build cache.
lock_dir="$source_dir/.build-bash.lock"
mkdir -- "$lock_dir" || { printf 'Another Bash build is active\n' >&2; exit 1; }
trap 'rmdir -- "$lock_dir"' EXIT
[[ ! -L "$build_dir" ]] || { printf 'Build cache must not be a symlink\n' >&2; exit 1; }
cmake -S "$source_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_dir" --config Release --parallel "$jobs"
ctest --test-dir "$build_dir" -C Release --output-on-failure
cmake --install "$build_dir" --config Release --prefix "$install_dir"
# Delete only this script's validated cache after a successful build and tests.
[[ "$build_dir" == "$source_dir/build-bash" && ! -L "$build_dir" ]] || exit 1
rm -r -- "$build_dir"
