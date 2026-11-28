#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$(mktemp -d "${TMPDIR:-/tmp}/axiom-make-options-XXXXXXXX")"
trap 'rm -r -- "$work"' EXIT
for enabled in 0 1 0; do
    make -C "$root/src" --no-print-directory -n "BUILD=$work" MODE=Release \
        "NOTEST=$enabled" "WITH_LTO=$enabled" native > "$work/commands.txt"
    if [[ "$enabled" == 1 ]]; then
        if grep -E 'tools/tests/.*\.(cpp|c)|stdlib/tests/.*\.cpp' "$work/commands.txt"; then exit 1; fi
        grep -q -- '-flto' "$work/commands.txt"
    else
        grep -q 'tools/tests/bytecode_tests.cpp' "$work/commands.txt"
        if grep -q -- '-flto' "$work/commands.txt"; then exit 1; fi
    fi
    [[ "$(cat "$work/lto-config.txt")" == "$enabled" ]]
    grep -q 'apps/axiomc.cpp' "$work/commands.txt"
done
printf 'int main(){return 0;}\n' > "$work/probe.cpp"
"${CXX:-c++}" -flto -O2 "$work/probe.cpp" -o "$work/probe"
"$work/probe"
bash -n "$root/tools/build-common.sh" "$root/tools/make/build.sh"
printf '%s\n' 'GNU Make test exclusion, LTO compilation and cache toggle checks passed'
