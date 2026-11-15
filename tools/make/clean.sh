#!/usr/bin/env bash
set -euo pipefail
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../src" && pwd -P)"
[[ -d "$1" ]] || exit 0
target="$(cd -- "$1" && pwd -P)"
[[ "$target" == "$source_dir"/build-make/* && "$target" != "$source_dir/build-make/" ]] || { printf 'Unsafe make cache cleanup\n' >&2; exit 1; }
rm -r -- "$target"
