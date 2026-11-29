#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
source_dir="$(cd -- "$script_dir/../../src" && pwd -P)"
build_dir="$(cd -- "$1" && pwd -P)"
bin="$build_dir/bin"
work="$build_dir/test-work"
mkdir -p -- "$work"
cd -- "$work"
bash -n "$script_dir"/*.sh "$script_dir/../compile-stdlib.sh"
bash "$script_dir/jobs-test.sh"
bash "$script_dir/../tests/build-selection-test.sh"
if grep -E 'CMAKE_COMMAND|CMakeFiles|/mnt/d/python|\bctest\b' "$source_dir/Makefile" "$source_dir/Makefile.msvc"; then
    printf 'Independent Make entry contains generated build dependencies\n' >&2; exit 1
fi
words() { sed -n "s/^$1 = //p" "$script_dir/targets.mk"; }
count=0
run() {
    printf 'TEST: %s\n' "$*"
    if "$@"; then ((++count)); else
        status=$?
        [[ "$status" == 77 ]] || { printf 'FAIL (%s): %s\n' "$status" "$*" >&2; exit "$status"; }
        printf 'SKIP: unsupported host capability\n'
    fi
}
for name in $(words TESTS) $(words CORE_TESTS); do
    if [[ "$name" == runtime_kernel_bench ]]; then run "$bin/$name" --check; else run "$bin/$name"; fi
done
run "$bin/run_list_c_test"
run "$bin/axbin-dump" "$build_dir/dump_program.axbin" --list --file "$work/dump file.h"
cmp "$build_dir/dump_program.h" "$work/dump file.h"
run "$bin/dynamic_import_tests" "$bin/libdynamic_import_probe.$([[ $(uname -s) == Darwin ]] && echo dylib || echo so)"
run "$bin/entity_stdlib_tests"
run "$bin/system_stdlib_tests" "$bin/system_dialog_probe"
suffix=so
[[ "$(uname -s)" != Darwin ]] || suffix=dylib
run "$bin/pathlib_tests" "$bin/libAxiomStd.$suffix" "$bin/std/pathlib.axbin"
run "$bin/aot_native_tests" "$(command -v as)" "$(command -v ld)" --executables
for name in $(words AOT_TESTS); do run "$bin/$name" "$(command -v as)" "$(command -v ld)"; done
run "$bin/pathlib_tests" "$bin/libAxiomStd.$suffix" "$bin/std/pathlib.axbin" "$(command -v as)" "$(command -v ld)"
run bash "$script_dir/dynamic-cli-test.sh" "$bin"
run bash "$source_dir/tool/tests/bash_build_test.sh" "$source_dir/.."

# Compile and execute the generated C++/assembly using the real C++ driver.
mkdir -p cpp
printf '%s\n' 'import os;func main:int(){value a:int=42;asm{push a;constant 7;SLCL a;pop a;}os::sleep(0);return a;}' > cpp/main.ax
run "$bin/axiomc" cpp/main.ax -o cpp/main.axbin
run "$bin/axiom-aot" cpp/main.axbin --cpp-allow -O -o cpp/main.cpp
run "${CXX:-c++}" -std=c++20 -Wall -Wextra -Werror cpp/main.cpp "$bin/libAxiomStd.$suffix" "-Wl,-rpath,$bin" -o cpp/main
if cpp/main; then status=0; else status=$?; fi
[[ "$status" == 42 ]] || { printf 'C++ AOT returned %s\n' "$status" >&2; exit 1; }
printf '%s\n' 'export;func answer:int(){return 42;}' > cpp/bundle.ax
run "$bin/axiomc" cpp/bundle.ax --library -o cpp/bundle.axbin
run "$bin/axiom-aot" cpp/bundle.axbin --cpp-allow --library -o cpp/bundle.cpp
run "${CXX:-c++}" -std=c++20 -fPIC -shared -Wall -Wextra -Werror cpp/bundle.cpp -o "cpp/bundle.$suffix"
printf '%s\n' '#include <dlfcn.h>' '#include <cstdint>' '#include <cstring>' 'int main(int argc,char**argv){if(argc!=2)return 2;auto lib=dlopen(argv[1],RTLD_NOW);auto p=lib?dlsym(lib,"axiom_export_0"):nullptr;if(!p)return 3;std::int64_t(*f)();static_assert(sizeof(f)==sizeof(p));std::memcpy(&f,&p,sizeof(f));return f()==42?0:4;}' > cpp/probe.cpp
dl_flags=()
[[ "$suffix" != so ]] || dl_flags=(-ldl)
run "${CXX:-c++}" cpp/probe.cpp "${dl_flags[@]}" -o cpp/probe
run cpp/probe "$work/cpp/bundle.$suffix"
if "$bin/axiom-aot" cpp/main.axbin --cpp-allow --asm >/dev/null 2>&1; then printf 'Conflicting AOT modes accepted\n' >&2; exit 1; fi

# Standalone standard-library failure must not replace published bytecode.
mkdir -p 'stdlib output'
run bash "$script_dir/../compile-stdlib.sh" --compiler "$bin/axiomc" --library-directory "$bin" --output "$work/stdlib output"
cp 'stdlib output/pathlib.axbin' original.axbin
printf '%s\n' pathlib pathlib > invalid-modules.txt
if bash "$script_dir/../compile-stdlib.sh" --compiler "$bin/axiomc" --library-directory "$bin" --output "$work/stdlib output" --manifest "$work/invalid-modules.txt" >/dev/null 2>&1; then exit 1; fi
cmp original.axbin 'stdlib output/pathlib.axbin'
printf '%s\n' ../pathlib > invalid-modules.txt
if bash "$script_dir/../compile-stdlib.sh" --compiler "$bin/axiomc" --library-directory "$bin" --output "$work/stdlib output" --manifest "$work/invalid-modules.txt" >/dev/null 2>&1; then exit 1; fi

# Exercise the same installer against an isolated prefix before publishing dist.
run bash "$script_dir/install.sh" "$build_dir" "$work/package with spaces"
for file in include/Axiom_Core.h include/axiom/runtime.h bin/LICENSE bin/include/AxiomStd.hpp bin/std/pathlib.axbin bin/std/pathlib.symbol; do
    [[ -f "$work/package with spaces/$file" ]] || { printf 'Missing installed file: %s\n' "$file" >&2; exit 1; }
done
run "$work/package with spaces/bin/axiomc" "$source_dir/tool/tests/dump_program.ax" -o "$work/package-test.axbin"
if "$work/package with spaces/bin/axiom" --vm "$work/package-test.axbin" one two; then status=0; else status=$?; fi
[[ "$status" == 42 ]] || { printf 'Installed runtime returned %s\n' "$status" >&2; exit 1; }
printf 'GNU Make regression suite passed: %s commands plus native C++/package checks\n' "$count"
if command -v pwsh >/dev/null 2>&1; then
    run pwsh -NoProfile -File "$source_dir/tool/tests/compiler_std_path_test.ps1" -Compiler "$bin/axiomc" -SourceDirectory "$source_dir"
    run pwsh -NoProfile -File "$source_dir/tool/tests/cli_output_test.ps1" \
        -Compiler "$bin/axiomc" -Runtime "$bin/axiom" -Aot "$bin/axiom-aot" -Dump "$bin/axbin-dump" \
        -Debugger "$bin/axiom-debug" -Assembler "$bin/axbin-as" \
        -NativeAssembler "$bin/tools/axiom-as" -Linker "$bin/tools/axiom-ld"
    run pwsh -NoProfile -File "$source_dir/tool/tests/lto_cli_test.ps1" \
        -Compiler "$bin/axiomc" -Runtime "$bin/axiom" -Aot "$bin/axiom-aot" -Dump "$bin/axbin-dump" \
        -Debugger "$bin/axiom-debug" -Assembler "$(command -v as)" -Linker "$(command -v ld)" -StdDirectory "$bin/std"
fi
