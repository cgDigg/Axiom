#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
library_dir="$script_dir/../src/dist/bin"
compiler=
output_dir=
source_dir="$script_dir/../src/std"
manifest="$script_dir/stdlib-modules.txt"
while [[ $# -gt 0 ]]; do
    [[ $# -ge 2 ]] || { printf 'Each option requires a value\n' >&2; exit 2; }
    case "$1" in
        --compiler) compiler="$2" ;;
        --output) output_dir="$2" ;;
        --library-directory) library_dir="$2" ;;
        --source) source_dir="$2" ;;
        --manifest) manifest="$2" ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
    esac
    shift 2
done
compiler="${compiler:-$library_dir/axiomc}"
output_dir="${output_dir:-$library_dir/std}"
cmake "-DCOMPILER=$compiler" "-DSOURCE_DIRECTORY=$source_dir" \
    "-DLIBRARY_DIRECTORY=$library_dir" "-DOUTPUT_DIRECTORY=$output_dir" \
    "-DMANIFEST=$manifest" -P "$script_dir/compile-stdlib.cmake"
