#!/usr/bin/env bash
set -euo pipefail
if (( BASH_VERSINFO[0] < 4 || (BASH_VERSINFO[0] == 4 && BASH_VERSINFO[1] < 4) )); then
    printf 'Bash 4.4 or newer is required\n' >&2; exit 1
fi
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
source "$script_dir/../build-options.sh"
source "$script_dir/../build-cache.sh"
for option in "$@"; do
    if [[ "$option" == --help ]]; then axiom_build_help; exit 0; fi
done
case "$(uname -s)" in Linux) platform=linux ;; Darwin) platform=macos ;; *) printf 'Use NMake/MSVC on Windows\n' >&2; exit 1 ;; esac
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../src" && pwd -P)"
jobs="${AXIOM_BUILD_JOBS:-2}"
mode=Debug
mode_flag=
check=0
no_test=0
lto=0
save_cache=0
add_docs=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --check) check=1; shift ;;
        --lto) lto=1; shift ;;
        --notest) no_test=1; shift ;;
        --save-cache) save_cache=1; shift ;;
        --add-docs) add_docs=1; shift ;;
        --build-wix|build_wix|--build_wix|--wix-update|wix_update|--wix_update)
            printf '%s\n' 'WiX MSI builds require Windows' >&2; exit 2 ;;
        --with-pdb) printf '%s\n' '--with-pdb requires Windows with MSVC' >&2; exit 2 ;;
        -j) [[ $# -ge 2 && "$2" =~ ^[1-9][0-9]*$ ]] || { printf '%s\n' '-j requires a positive integer' >&2; exit 2; }; jobs="$2"; shift 2 ;;
        -j*) jobs="${1#-j}"; [[ "$jobs" =~ ^[1-9][0-9]*$ ]] || { printf '%s\n' '-j requires a positive integer' >&2; exit 2; }; shift ;;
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
make_command="${MAKE:-make}"
"$make_command" --version | grep -q 'GNU Make' || { printf 'GNU Make is required (use MAKE=gmake)\n' >&2; exit 1; }
command -v "${CXX:-c++}" >/dev/null
command -v "${CC:-cc}" >/dev/null
command -v as >/dev/null
command -v ld >/dev/null
if [[ "$check" == 1 ]]; then printf 'GNU Make environment ready; configuration=%s; parallel jobs=%s\n' "$mode" "$jobs"; exit 0; fi
for cache in "$source_dir/build-make" "$source_dir/build-make/$platform" "$source_dir/build-make/$platform/$mode" "$source_dir/build-make/$platform/bootstrap"; do
    [[ ! -L "$cache" ]] || { printf 'Build cache must not be a symbolic link\n' >&2; exit 2; }
done
lock="$source_dir/.build-make.lock"
mkdir -- "$lock" || { printf 'Another make build is active\n' >&2; exit 1; }
trap 'rmdir -- "$lock"' EXIT
axiom_initialize_build_cache "$source_dir" "$source_dir/build-make/$platform/$mode"
cd -- "$source_dir"
rewrite=0
runtime=
if [[ "$mode" == Release ]]; then
    axiom_initialize_build_cache "$source_dir" "$source_dir/build-make/$platform/bootstrap"
    axiom_build_step "Bootstrap compiler/AOT/runtime object" "$source_dir/build-make/$platform/bootstrap" "$make_command" -f Makefile -j"$jobs" "BUILD=build-make/$platform/bootstrap" MODE=Release RUNTIME_REWRITE=0 NOTEST=1 "WITH_LTO=$lto" runtime-object
    rewrite=1
    runtime="$source_dir/build-make/$platform/bootstrap/runtime/primitives.o"
fi
axiom_build_step "GNU Make SDK and standard-library compilation" "$source_dir/build-make/$platform/$mode" "$make_command" -f Makefile -j"$jobs" "BUILD=build-make/$platform/$mode" "MODE=$mode" "RUNTIME_REWRITE=$rewrite" "RUNTIME_OBJECT=$runtime" "NOTEST=$no_test" "WITH_LTO=$lto" all
prefix="${AXIOM_INSTALL_PREFIX:-$source_dir/dist}"
axiom_build_step "GNU Make tests and installation" "$source_dir/build-make/$platform/$mode" "$make_command" -f Makefile -j"$jobs" "BUILD=build-make/$platform/$mode" "MODE=$mode" "RUNTIME_REWRITE=$rewrite" "RUNTIME_OBJECT=$runtime" "PREFIX=$prefix" "NOTEST=$no_test" "WITH_LTO=$lto" install
if [[ "$add_docs" == 1 ]]; then axiom_copy_docs "$source_dir/../docs" "$prefix"; fi
if [[ "$save_cache" == 0 ]]; then
    bash "$script_dir/clean.sh" "$source_dir/build-make/$platform/$mode"
    if [[ "$mode" == Release ]]; then bash "$script_dir/clean.sh" "$source_dir/build-make/$platform/bootstrap"; fi
fi
