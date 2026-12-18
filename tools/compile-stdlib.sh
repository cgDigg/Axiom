#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
source "$script_dir/build-options.sh"
library_dir="$script_dir/../src/dist/bin"
compiler=
output_dir=
source_dir="$script_dir/../src/std"
runtime=
while [[ $# -gt 0 ]]; do
    [[ $# -ge 2 ]] || { printf 'Each option requires a value\n' >&2; exit 2; }
    case "$1" in
        --compiler) compiler="$2" ;;
        --output) output_dir="$2" ;;
        --library-directory) library_dir="$2" ;;
        --source) source_dir="$2" ;;
        --runtime) runtime="$2" ;;
        *) printf 'Unknown option: %s\n' "$1" >&2; exit 2 ;;
    esac
    shift 2
done
compiler="${compiler:-$library_dir/axiomc}"
output_dir="${output_dir:-$library_dir/std}"
source_dir="$(cd -- "$source_dir" && pwd -P)"
compiler="$(cd -- "$(dirname -- "$compiler")" && pwd -P)/$(basename -- "$compiler")"
runtime="${runtime:-$(dirname -- "$compiler")/axiom}"
runtime="$(cd -- "$(dirname -- "$runtime")" && pwd -P)/$(basename -- "$runtime")"
mkdir -p -- "$output_dir"
output_dir="$(cd -- "$output_dir" && pwd -P)"
[[ "$source_dir" != "$output_dir" ]] || { printf 'Output must not be the source directory\n' >&2; exit 1; }
lock="$output_dir/.compile-stdlib.lockdir"
mkdir -- "$lock" || { printf 'Standard-library output is already in use\n' >&2; exit 1; }
trap 'rmdir -- "$lock"' EXIT
stage="$(mktemp -d "$output_dir/.stdlib-stage-XXXXXXXXXX")"
axiom_build_step "Standard library: compile axbuild" "$stage" "$compiler" "$script_dir/../src/lib/axbuild.ax" -I "$library_dir" -o "$stage/axbuild.axbin"
(cd -- "$source_dir" && axiom_build_step "Standard library: build modules" "$stage" "$runtime" --vm "$stage/axbuild.axbin" build --compiler "$compiler" --output-dir "$stage/modules")
artifacts="$stage/modules"
shopt -s nullglob
binaries=("$artifacts/"*.axbin)
[[ ${#binaries[@]} -gt 0 ]] || { printf 'axbuild produced no bytecode\n' >&2; exit 1; }
modules=()
for binary in "${binaries[@]}"; do
    module="$(basename -- "$binary" .axbin)"
    [[ -f "$artifacts/$module.symbol" ]] || { printf 'Missing symbol table: %s\n' "$module" >&2; exit 1; }
    modules+=("$module")
done
for module in "${modules[@]}"; do
    cp -- "$artifacts/$module.axbin" "$artifacts/$module.symbol" "$output_dir/"
    if [[ -f "$artifacts/$module.axdb" ]]; then cp -- "$artifacts/$module.axdb" "$output_dir/";
    elif [[ -f "$output_dir/$module.axdb" ]]; then rm -- "$output_dir/$module.axdb"; fi
done
[[ "$stage" == "$output_dir"/.stdlib-stage-* && ! -L "$stage" ]] || exit 1
rm -r -- "$stage"
printf 'Standard-library modules compiled: %s\n' "${modules[*]}"
