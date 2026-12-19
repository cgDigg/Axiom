#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$(mktemp -d "${TMPDIR:-/tmp}/axiom-make-options-XXXXXXXX")"
case "$(uname -s)" in
    Linux) platform=linux ;;
    Darwin) platform=macos ;;
    *) printf 'GNU Make probe requires Linux or macOS\n' >&2; exit 1 ;;
esac
mkdir -p "$root/src/build-make/$platform"
cache="$(mktemp -d "$root/src/build-make/$platform/options-XXXXXXXX")"
trap 'rm -r -- "$work" "$cache"' EXIT
for enabled in 0 1 0; do
    make -C "$root/src" --no-print-directory -n "BUILD=$cache" MODE=Release \
        "NOTEST=$enabled" "WITH_LTO=$enabled" native > "$work/commands.txt"
    if [[ "$enabled" == 1 ]]; then
        if grep -E 'src/cpp/tests/.*\.(cpp|c)' "$work/commands.txt"; then exit 1; fi
        grep -q -- '-flto' "$work/commands.txt"
    else
        grep -q 'src/cpp/tests/bytecode_tests.cpp' "$work/commands.txt"
        if grep -q -- '-flto' "$work/commands.txt"; then exit 1; fi
    fi
    [[ "$(cat "$cache/lto-config.txt")" == "$enabled" ]]
    grep -q 'apps/axiomc.cpp' "$work/commands.txt"
done
printf 'int main(){return 0;}\n' > "$work/probe.cpp"
"${CXX:-c++}" -flto -O2 "$work/probe.cpp" -o "$work/probe"
"$work/probe"
bash -n "$root/tools/build-common.sh" "$root/tools/make/build.sh"
printf '%s\n' 'GNU Make test exclusion, LTO compilation and cache toggle checks passed'
