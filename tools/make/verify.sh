#!/usr/bin/env bash
# Full pipeline test: any accidental configure/test-framework invocation fails.
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
source_dir="$(cd -- "$script_dir/../../src" && pwd -P)"
mode="${1:-Release}"
[[ "$mode" == Debug || "$mode" == Release ]] || exit 2
case "$(uname -s)" in Darwin) platform=macos ;; *) platform=linux ;; esac
prefix="$source_dir/build-make/$platform/package-$mode"
mkdir -p -- "$source_dir/build-make/$platform"
poison="$(mktemp -d "$source_dir/build-make/$platform/no-cmake-XXXXXXXXXX")"
trap 'bash "$script_dir/clean.sh" "$poison"' EXIT
for tool in cmake ctest; do
    printf '%s\n' '#!/bin/sh' 'echo "Forbidden build-framework invocation" >&2' 'exit 99' > "$poison/$tool"
    chmod +x "$poison/$tool"
done
export PATH="$poison:$PATH"
export AXIOM_INSTALL_PREFIX="$prefix"
export AXIOM_BUILD_SYSTEM=make
[[ "$(command -v cmake)" == "$poison/cmake" ]] || exit 1
bash "$source_dir/../build.sh" "${2:-4}" --config "$mode"
[[ ! -d "$source_dir/build-make/$platform/$mode" ]] || { printf 'Successful build cache was not cleaned\n' >&2; exit 1; }
printf '%s\n' 'import os;func main:int(){os::sleep(0);return 42;}' > "$poison/proof.ax"
"$prefix/bin/axiomc" "$poison/proof.ax" -o "$poison/proof.axbin"
"$prefix/bin/axiom-aot" "$poison/proof.axbin" --system-tools --assembler "$(command -v as)" --linker "$(command -v ld)" -o "$poison/proof"
if "$poison/proof"; then status=0; else status=$?; fi
[[ "$status" == 42 ]] || { printf 'Relocated AOT returned %s\n' "$status" >&2; exit 1; }
printf 'Complete %s pipeline verified without CMake/CTest; relocated SDK works after cache cleanup\n' "$mode"
