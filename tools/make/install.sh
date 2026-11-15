#!/usr/bin/env bash
set -euo pipefail
source_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../../src" && pwd -P)"
build_dir="$(cd -- "$1" && pwd -P)"
[[ -n "$2" && "$2" != / ]] || exit 1
mkdir -p -- "$2"
prefix="$(cd -- "$2" && pwd -P)"
[[ "$prefix" != "$source_dir" && "$prefix" != "${source_dir%/src}" && "$prefix" != "$build_dir" ]] || exit 1
bin="$build_dir/bin"
mkdir -p -- "$prefix/bin/tools" "$prefix/lib" "$prefix/include/axiom" "$prefix/bin/include" "$prefix/bin/std"
for name in axiom axiomc axiom-aot axiom-debug axbin-dump axbin-as; do cp -- "$bin/$name" "$prefix/bin/"; done
cp -- "$bin/tools/axiom-as" "$bin/tools/axiom-ld" "$prefix/bin/tools/"
for library in "$bin"/*.so "$bin"/*.dylib; do
    [[ "$library" != "$bin"/libdynamic_import_probe.* ]] || continue
    [[ -f "$library" ]] && cp -- "$library" "$prefix/bin/"
done
cp -- "$build_dir/lib/"*.a "$prefix/lib/"
for library in "$bin"/libAxiomStd.so "$bin"/libAxiomStd.dylib; do [[ -f "$library" ]] && cp -- "$library" "$prefix/lib/"; done
cp -R -- "$source_dir/include/." "$source_dir/../stdlib/include/." "$prefix/include/"
cp -R -- "$source_dir/header/." "$prefix/include/axiom/"
cp -R -- "$source_dir/../stdlib/include/." "$source_dir/Clib/include/." "$prefix/bin/include/"
cp -- "$source_dir/../LICENSE" "$prefix/bin/LICENSE"
cp -- "$source_dir/std/"*.ax "$prefix/bin/std/"
for declaration in "$source_dir/std/"*.axi; do
    if [[ -f "$declaration" ]]; then cp -- "$declaration" "$prefix/bin/std/"; fi
done
for file in "$bin/std/"*.axbin "$bin/std/"*.symbol "$bin/std/"*.axdb; do [[ -f "$file" ]] && cp -- "$file" "$prefix/bin/std/"; done
for legacy in libAxiomNative.so libAxiomNative.dylib libAxiomSystem.so libAxiomSystem.dylib include/AxiomSystem.hpp; do
    [[ ! -f "$prefix/bin/$legacy" ]] || rm -- "$prefix/bin/$legacy"
done
printf 'Installed SDK to %s\n' "$prefix"
