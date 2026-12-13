#!/usr/bin/env bash
set -euo pipefail
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../src" && pwd -P)"
case "$(uname -s)" in Linux) platform=linux ;; Darwin) platform=macos ;; *) exit 2 ;; esac
[[ -d "$1" ]] || exit 0
target="$(cd -- "$1" && pwd -P)"
[[ "$target" == "$source_dir"/build-make/"$platform"/* && "$target" != "$source_dir/build-make/$platform/" ]] || { printf 'Unsafe make cache cleanup\n' >&2; exit 1; }
rm -r -- "$target"
