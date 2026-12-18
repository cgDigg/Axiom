#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
source_dir="$(cd -- "$script_dir/../src" && pwd -P)"
source "$script_dir/build-options.sh"
source "$script_dir/build-cache.sh"
for option in "$@"; do
    if [[ "$option" == --help ]]; then axiom_build_help; exit 0; fi
done
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        ps_args=()
        while [[ $# -gt 0 ]]; do
            case "$1" in
                --check) ps_args+=(-Check) ;;
                -j)
                    [[ $# -ge 2 && "$2" =~ ^[1-9][0-9]*$ ]] || { printf '%s\n' '-j requires a positive integer' >&2; exit 2; }
                    ps_args+=(-Jobs "$2"); shift ;;
                -j[0-9]*) ps_args+=(-Jobs "${1#-j}") ;;
                [1-9]*) ps_args+=(-Jobs "$1") ;;
                *) ps_args+=("$1") ;;
            esac
            shift
        done
        exec pwsh -NoProfile -File "$(cygpath -w "$source_dir/build.ps1")" "${ps_args[@]}" ;;
esac
for option in "$@"; do
    case "$option" in
        --with-pdb) printf '%s\n' '--with-pdb requires Windows with MSVC' >&2; exit 2 ;;
        --build-wix|build_wix|--build_wix|--wix-update|wix_update|--wix_update)
            printf '%s\n' 'WiX MSI builds require Windows' >&2; exit 2 ;;
    esac
done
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
lto=OFF
save_cache=0
add_docs=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --check) check=1; shift ;;
        --lto) lto=ON; shift ;;
        --notest) no_test=1; shift ;;
        --save-cache) save_cache=1; shift ;;
        --add-docs) add_docs=1; shift ;;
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
case "$(uname -s)" in Linux) platform=linux ;; Darwin) platform=macos ;; *) printf 'Unsupported build platform\n' >&2; exit 2 ;; esac
build="$source_dir/build-cmake/$platform/$mode"
[[ ! -L "$source_dir/build-cmake" && ! -L "$source_dir/build-cmake/$platform" && ! -L "$build" && ! -L "$build/bootstrap" ]] || { printf 'Build cache must not be a symbolic link\n' >&2; exit 2; }
lock="$source_dir/.build-cmake.lockdir"
mkdir -- "$lock" || { printf 'Another CMake build is active\n' >&2; exit 1; }
trap 'rmdir -- "$lock"' EXIT
axiom_initialize_build_cache "$source_dir" "$build"
multi_config=0
case "${CMAKE_GENERATOR:-}" in 'Ninja Multi-Config'|Xcode) multi_config=1 ;; esac
testing=ON
[[ "$no_test" == 0 ]] || testing=OFF
configure=(-S "$source_dir" -B "$build" -DAXIOM_RUNTIME_REWRITE=OFF)
if [[ "$mode" == Release ]]; then
    bootstrap="$build/bootstrap"
    axiom_initialize_build_cache "$build" "$bootstrap"
    bootstrap_configure=(-S "$source_dir" -B "$bootstrap" -DAXIOM_RUNTIME_REWRITE=OFF -DAXIOM_BUILD_RUNTIME_OBJECT=ON -DBUILD_TESTING=OFF "-DAXIOM_WITH_LTO=$lto")
    if [[ "$multi_config" == 0 ]]; then bootstrap_configure+=(-DCMAKE_BUILD_TYPE=Release); fi
    axiom_build_step "Bootstrap configure" "$bootstrap" cmake "${bootstrap_configure[@]}"
    axiom_build_step "Bootstrap compiler/AOT/runtime object" "$bootstrap" cmake --build "$bootstrap" --config Release --target axiom_runtime_object --parallel "$jobs"
    configure=(-S "$source_dir" -B "$build" -DAXIOM_RUNTIME_REWRITE=ON "-DAXIOM_RUNTIME_REWRITE_OBJECT=$bootstrap/runtime/primitives.o")
fi
configure+=("-DBUILD_TESTING=$testing" "-DAXIOM_WITH_LTO=$lto")
if [[ "$multi_config" == 0 ]]; then configure+=("-DCMAKE_BUILD_TYPE=$mode"); fi
axiom_build_step "CMake configure" "$build" cmake "${configure[@]}"
axiom_build_step "SDK and standard-library compilation" "$build" cmake --build "$build" --config "$mode" --parallel "$jobs"
if [[ "$no_test" == 0 ]]; then
    axiom_build_step "Tests" "$build" ctest --test-dir "$build" -C "$mode" --output-on-failure
fi
prefix="${AXIOM_INSTALL_PREFIX:-$source_dir/dist}"
axiom_build_step "Installation" "$build" cmake --install "$build" --config "$mode" --prefix "$prefix"
if [[ "$add_docs" == 1 ]]; then axiom_copy_docs "$source_dir/../docs" "$prefix"; fi
if [[ "$save_cache" == 0 ]]; then
    target="$(cd -- "$build" && pwd -P)"
    [[ "$target" == "$source_dir/build-cmake/$platform/$mode" ]] || { printf 'Unsafe CMake cache cleanup\n' >&2; exit 1; }
    rm -r -- "$target"
fi
printf 'CMake build and installation completed\n'
