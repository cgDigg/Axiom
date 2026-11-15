#!/usr/bin/env bash
set -euo pipefail
bin="$(cd -- "$1" && pwd -P)"
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$bin/../dynamic-cli"
mkdir -p -- "$work"
suffix=so
[[ $(uname -s) != Darwin ]] || suffix=dylib
expect42() {
    local status=0
    "$@" || status=$?
    [[ $status == 42 ]] || { printf 'Expected 42, got %s: %s\n' "$status" "$*" >&2; exit 1; }
}
"$bin/axiomc" "$root/src/tools/tests/dynamic_native.ax" -o "$work/main.axbin"
"$bin/axiomc" "$root/src/tools/tests/axi_native.ax" -o "$work/axi.axbin"
expect42 "$bin/axiom" --vm "$work/axi.axbin" "$bin/libdynamic_import_probe.$suffix"
expect42 "$bin/axiom" "$work/axi.axbin" "$bin/libdynamic_import_probe.$suffix"
"$bin/axiom-aot" "$work/axi.axbin" -o "$work/axi"
expect42 "$work/axi" "$bin/libdynamic_import_probe.$suffix"
expect42 "$bin/axiom" --vm "$work/main.axbin" "$bin/libdynamic_import_probe.$suffix"
expect42 "$bin/axiom" "$work/main.axbin" "$bin/libdynamic_import_probe.$suffix"
"$bin/axiom-aot" "$work/main.axbin" -o "$work/main"
expect42 "$work/main" "$bin/libdynamic_import_probe.$suffix"
status=0
"$work/main" "$work/missing.$suffix" >"$work/missing.log" 2>&1 || status=$?
[[ $status == 1 ]]
grep -q 'dynamic library not found' "$work/missing.log"
"$bin/axiom-aot" "$work/main.axbin" --cpp-allow -O -o "$work/main.cpp"
"${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror "$work/main.cpp" "$bin/libAxiomStd.$suffix" -Wl,-rpath,"$bin" -o "$work/main-cpp"
expect42 "$work/main-cpp" "$bin/libdynamic_import_probe.$suffix"
printf '%s\n' 'export;func answer:public int(){return 42;}' > "$work/provider.ax"
"$bin/axiomc" "$work/provider.ax" --library -o "$work/provider.axbin"
"$bin/axiom-aot" "$work/provider.axbin" --library -o "$work/provider.$suffix"
"$bin/axiomc" "$root/src/tools/tests/dynamic_scalar.ax" -o "$work/scalar.axbin"
expect42 "$bin/axiom" --vm "$work/scalar.axbin" "$work/provider.$suffix"
"$bin/axiom-aot" "$work/scalar.axbin" -o "$work/scalar"
expect42 "$work/scalar" "$work/provider.$suffix"
"$bin/axiom-aot" "$work/provider.axbin" --library --cpp-allow -o "$work/provider.cpp"
shared=-shared
[[ $(uname -s) != Darwin ]] || shared=-dynamiclib
"${CXX:-c++}" -std=c++20 -fPIC "$shared" -Wall -Wextra -Werror "$work/provider.cpp" -o "$work/provider-cpp.$suffix"
expect42 "$work/scalar" "$work/provider-cpp.$suffix"
printf '%s\n' 'Dynamic import VM, mixed JIT, native AOT and C++ AOT CLI checks passed'
