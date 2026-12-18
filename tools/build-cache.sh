#!/usr/bin/env bash
# Shared cache format version for SDK build drivers.
axiom_initialize_build_cache() {
    local root target version_file current stored path marker
    root="$(cd -- "$1" && pwd -P)" || return 1
    target="$2"
    version_file="$(dirname -- "${BASH_SOURCE[0]}")/build-cache-version.txt"
    current="$(cat -- "$version_file")" || return 1
    [[ "$current" =~ ^[0-9]{1,9}$ ]] && (( 10#$current > 0 )) || {
        printf 'Invalid build cache version: %s\n' "$version_file" >&2; return 1;
    }
    [[ "$target" == "$root/"* && "$target" != */ && "$target" != *//* &&
       "/$target/" != */../* && "/$target/" != */./* ]] || {
        printf 'Unsafe build cache directory: %s\n' "$target" >&2; return 1;
    }
    path="$target"
    while [[ "$path" != "$root" ]]; do
        [[ ! -L "$path" && ( ! -e "$path" || -d "$path" ) ]] || {
            printf 'Build cache must be a real directory: %s\n' "$path" >&2; return 1;
        }
        path="${path%/*}"
    done
    marker="$target/.axiom-build-version"
    [[ ! -L "$marker" && ! -d "$marker" ]] || {
        printf 'Invalid build cache version marker: %s\n' "$marker" >&2; return 1;
    }
    stored=0
    if [[ -f "$marker" ]]; then
        stored="$(cat -- "$marker")" || return 1
        [[ "$stored" =~ ^[0-9]{1,9}$ ]] || stored=0
    fi
    current=$((10#$current))
    stored=$((10#$stored))
    if (( stored > current )); then
        printf 'Build cache version %s is newer than supported version %s: %s\n' "$stored" "$current" "$target" >&2
        return 1
    fi
    if (( stored == current )); then return 0; fi
    if [[ -e "$target" ]]; then
        printf 'Rebuilding cache format %s -> %s : %s\n' "$stored" "$current" "$target" >&2
        rm -r -- "$target" || return 1
    fi
    mkdir -p -- "$target" || return 1
    printf '%s\n' "$current" > "$marker"
}
if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    set -euo pipefail
    [[ $# -eq 2 ]] || exit 2
    axiom_initialize_build_cache "$@"
fi
