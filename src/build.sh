#!/usr/bin/env bash
set -euo pipefail
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$source_dir/build-bash"
install_dir="${AXIOM_INSTALL_PREFIX:-$source_dir/dist}"
jobs="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
configuration=Debug
check=0
mode_flag=
while [[ $# -gt 0 ]]; do
    case "$1" in
        --check) check=1; shift ;;
        --debug|--release)
            [[ -z "$mode_flag" || "$mode_flag" == "$1" ]] || { printf 'Conflicting build modes\n' >&2; exit 2; }
            mode_flag="$1"; shift ;;
        --config) [[ $# -ge 2 ]] || exit 2; configuration="$2"; shift 2 ;;
        *) [[ "$1" =~ ^[1-9][0-9]*$ ]] || { printf 'usage: build.sh [jobs] [--config Debug|Release] [--check]\n' >&2; exit 2; }; jobs="$1"; shift ;;
    esac
done
if [[ "$mode_flag" == --debug ]]; then configuration=Debug; fi
if [[ "$mode_flag" == --release ]]; then configuration=Release; fi
[[ "$configuration" == Debug || "$configuration" == Release ]] || exit 2
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { printf 'Jobs must be positive\n' >&2; exit 2; }
if [[ "$check" == 1 ]]; then
    command -v cmake >/dev/null
    command -v ctest >/dev/null
    printf 'Bash build environment ready; configuration=%s\n' "$configuration"
    exit 0
fi
# Atomic directory lock avoids two instances sharing a build cache.
lock_dir="$source_dir/.build-bash.lock"
mkdir -- "$lock_dir" || { printf 'Another Bash build is active\n' >&2; exit 1; }
trap 'rmdir -- "$lock_dir"' EXIT
[[ ! -L "$build_dir" ]] || { printf 'Build cache must not be a symlink\n' >&2; exit 1; }
runtime_arguments=(-DAXIOM_RUNTIME_REWRITE=OFF)
if [[ "$configuration" == Release ]]; then
    bootstrap="$build_dir/bootstrap"
    cmake -S "$source_dir" -B "$bootstrap" -DCMAKE_BUILD_TYPE=Release \
        -DAXIOM_RUNTIME_REWRITE=OFF -DAXIOM_BUILD_RUNTIME_OBJECT=ON
    cmake --build "$bootstrap" --config Release --target axiom_runtime_object --parallel "$jobs"
    runtime_arguments=(-DAXIOM_RUNTIME_REWRITE=ON "-DAXIOM_RUNTIME_REWRITE_OBJECT=$bootstrap/runtime/primitives.o")
fi
cmake -S "$source_dir" -B "$build_dir" "-DCMAKE_BUILD_TYPE=$configuration" "${runtime_arguments[@]}"
cmake --build "$build_dir" --config "$configuration" --parallel "$jobs"
ctest --test-dir "$build_dir" -C "$configuration" --output-on-failure
cmake --install "$build_dir" --config "$configuration" --prefix "$install_dir"
# Delete only this script's validated cache after a successful build and tests.
[[ "$build_dir" == "$source_dir/build-bash" && ! -L "$build_dir" ]] || exit 1
rm -r -- "$build_dir"
