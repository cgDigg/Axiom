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
[[ -f "$compiler" && -f "$manifest" ]] || { printf 'Compiler or manifest does not exist\n' >&2; exit 1; }
source_dir="$(cd -- "$source_dir" && pwd -P)"
modules=()
while IFS= read -r module || [[ -n "$module" ]]; do
    module="${module%$'\r'}"
    module="${module#"${module%%[![:space:]]*}"}"
    module="${module%"${module##*[![:space:]]}"}"
    [[ -z "$module" || "$module" == \#* ]] && continue
    [[ "$module" =~ ^[A-Za-z_][A-Za-z0-9_]*$ ]] || { printf 'Invalid module: %s\n' "$module" >&2; exit 1; }
    for previous in "${modules[@]}"; do [[ "$previous" != "$module" ]] || { printf 'Duplicate module\n' >&2; exit 1; }; done
    [[ -f "$source_dir/$module.ax" ]] || { printf 'Missing source: %s.ax\n' "$module" >&2; exit 1; }
    modules+=("$module")
done < "$manifest"
[[ ${#modules[@]} -gt 0 ]] || { printf 'Module manifest is empty\n' >&2; exit 1; }
mkdir -p -- "$output_dir"
output_dir="$(cd -- "$output_dir" && pwd -P)"
[[ "$source_dir" != "$output_dir" ]] || { printf 'Output must not be the source directory\n' >&2; exit 1; }
lock="$output_dir/.compile-stdlib.lockdir"
mkdir -- "$lock" || { printf 'Standard-library output is already in use\n' >&2; exit 1; }
trap 'rmdir -- "$lock"' EXIT
stage="$(mktemp -d "$output_dir/.stdlib-stage-XXXXXXXXXX")"
for module in "${modules[@]}"; do
    "$compiler" "$source_dir/$module.ax" --library -I "$library_dir" -I "$stage" -o "$stage/$module.axbin" || {
        printf 'Compilation failed: %s; staging kept at %s\n' "$module" "$stage" >&2; exit 1;
    }
    [[ -f "$stage/$module.axbin" && -f "$stage/$module.symbol" ]] || { printf 'Compiler outputs missing\n' >&2; exit 1; }
done
for module in "${modules[@]}"; do
    cp -- "$stage/$module.axbin" "$stage/$module.symbol" "$output_dir/"
    if [[ -f "$stage/$module.axdb" ]]; then cp -- "$stage/$module.axdb" "$output_dir/";
    elif [[ -f "$output_dir/$module.axdb" ]]; then rm -- "$output_dir/$module.axdb"; fi
done
[[ "$stage" == "$output_dir"/.stdlib-stage-* && ! -L "$stage" ]] || exit 1
rm -r -- "$stage"
printf 'Standard-library modules compiled: %s\n' "${modules[*]}"
