#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
source_dir="$(cd -- "$script_dir/../src" && pwd -P)"
backend="${AXIOM_BUILD_SYSTEM:-auto}"
case "$backend" in auto|cmake|make) ;; *) printf 'AXIOM_BUILD_SYSTEM must be auto, cmake or make\n' >&2; exit 2 ;; esac
if [[ "$backend" == make ]] || { [[ "$backend" == auto ]] && ! command -v cmake >/dev/null; }; then
    exec bash "$script_dir/make/build.sh" "$@"
fi
command -v cmake >/dev/null
jobs="${AXIOM_BUILD_JOBS:-${CMAKE_BUILD_PARALLEL_LEVEL:-2}}"
mode=Debug
mode_flag=
check=0
no_test=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --check) check=1; shift ;;
        --notest) no_test=1; shift ;;
        -j) [[ $# -ge 2 && "$2" =~ ^[1-9][0-9]*$ ]] || { printf '%s\n' '-j requires a positive integer' >&2; exit 2; }; jobs="$2"; shift 2 ;;
        -j*) jobs="${1#-j}"; [[ "$jobs" =~ ^[1-9][0-9]*$ ]] || exit 2; shift ;;
        --debug|--release)
            [[ -z "$mode_flag" || "$mode_flag" == "$1" ]] || { printf 'Conflicting build modes\n' >&2; exit 2; }
            mode_flag="$1"; shift ;;
        --config) [[ $# -ge 2 ]] || exit 2; mode="$2"; shift 2 ;;
        *) [[ "$1" =~ ^[1-9][0-9]*$ ]] || { printf 'Invalid build argument: %s\n' "$1" >&2; exit 2; }; jobs="$1"; shift ;;
    esac
done
[[ "$mode_flag" != --debug ]] || mode=Debug
[[ "$mode_flag" != --release ]] || mode=Release
[[ "$mode" == Debug || "$mode" == Release ]] || exit 2
[[ "$jobs" =~ ^[1-9][0-9]*$ ]] || exit 2
if [[ "$no_test" == 0 ]]; then command -v ctest >/dev/null; fi
if [[ "$check" == 1 ]]; then printf 'CMake build environment ready; configuration=%s; parallel jobs=%s\n' "$mode" "$jobs"; exit 0; fi
build="$source_dir/build-cmake/$mode"
[[ ! -L "$source_dir/build-cmake" && ! -L "$build" && ! -L "$build/bootstrap" ]] || { printf 'Build cache must not be a symbolic link\n' >&2; exit 2; }
lock="$source_dir/.build-cmake.lockdir"
mkdir -- "$lock" || { printf 'Another CMake build is active\n' >&2; exit 1; }
trap 'rmdir -- "$lock"' EXIT
multi_config=0
case "${CMAKE_GENERATOR:-}" in 'Ninja Multi-Config'|Xcode) multi_config=1 ;; esac
configure=(-S "$source_dir" -B "$build" -DAXIOM_RUNTIME_REWRITE=OFF)
if [[ "$mode" == Release ]]; then
    bootstrap="$build/bootstrap"
    bootstrap_configure=(-S "$source_dir" -B "$bootstrap" -DAXIOM_RUNTIME_REWRITE=OFF -DAXIOM_BUILD_RUNTIME_OBJECT=ON)
    if [[ "$multi_config" == 0 ]]; then bootstrap_configure+=(-DCMAKE_BUILD_TYPE=Release); fi
    cmake "${bootstrap_configure[@]}"
    cmake --build "$bootstrap" --config Release --target axiom_runtime_object --parallel "$jobs"
    configure=(-S "$source_dir" -B "$build" -DAXIOM_RUNTIME_REWRITE=ON "-DAXIOM_RUNTIME_REWRITE_OBJECT=$bootstrap/runtime/primitives.o")
fi
if [[ "$multi_config" == 0 ]]; then configure+=("-DCMAKE_BUILD_TYPE=$mode"); fi
cmake "${configure[@]}"
cmake --build "$build" --config "$mode" --parallel "$jobs"
if [[ "$no_test" == 0 ]]; then
    ctest --test-dir "$build" -C "$mode" --output-on-failure
fi
cmake --install "$build" --config "$mode" --prefix "${AXIOM_INSTALL_PREFIX:-$source_dir/dist}"
target="$(cd -- "$build" && pwd -P)"
[[ "$target" == "$source_dir/build-cmake/$mode" ]] || { printf 'Unsafe CMake cache cleanup\n' >&2; exit 1; }
rm -r -- "$target"
printf 'CMake build and installation completed\n'
